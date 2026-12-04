"""In-memory model of the U1 assignment flow, for host tests only."""

import json
import re
from dataclasses import dataclass, replace
from enum import Enum, auto


@dataclass(frozen=True)
class Candidate:
    spool_id: int
    uid: str
    generation: int = 1
    config_generation: int = 1
    observed_at: int = 0
    source: str = "card_uids"
    present: bool = True


@dataclass(frozen=True)
class Spool:
    spool_id: int
    card_uids: str
    archived: bool = False


@dataclass(frozen=True)
class Status:
    spool_ids: tuple[int, ...] = (7, 2, 5, 6)
    afc_ids: tuple[int, ...] = (7, 2, 5, 6)
    mapping: tuple[int, ...] = (1, 0, 3, 2)
    reader_uids: tuple = (0, 0, 0, 0)
    printer_state: str = "standby"
    klippy: str = "ready"
    idle: str = "Idle"
    sd_active: bool = False
    paused: bool = False
    observed_at: int = 0


class Result(Enum):
    REFUSED = auto()
    ALREADY_ASSIGNED = auto()
    CONFIRMED = auto()
    CONFLICT = auto()
    UNKNOWN = auto()


def _uid_matches(stored, uid):
    try:
        value = json.loads(stored)
    except (TypeError, ValueError):
        return False
    return isinstance(value, str) and uid in (part.strip().upper() for part in value.split(","))


def _empty_reader_uid(value):
    return (type(value) is int and value == 0) or (
        isinstance(value, (tuple, list)) and not value
    )


def _safe_status(status, channel, now):
    return (
        status is not None
        and 0 <= now - status.observed_at <= 2
        and status.klippy == "ready"
        and status.printer_state in ("standby", "complete", "cancelled")
        and status.idle in ("Idle", "Ready")
        and status.sd_active is False
        and status.paused is False
        and len(status.mapping) == 4
        and all(type(channel) is int for channel in status.mapping)
        and set(status.mapping) == {0, 1, 2, 3}
        and len(status.spool_ids) == 4
        and all(type(value) is int and value >= 0 for value in status.spool_ids)
        and status.afc_ids == status.spool_ids
        and len(status.reader_uids) == 4
        and _empty_reader_uid(status.reader_uids[channel])
    )


class Simulator:
    """Models a delayed command and stale, unavailable, or conflicting readback."""

    def __init__(self, *, status=None, spools=()):
        self.status = status or Status()
        self.spools = tuple(spools)
        self.inventory_complete = True
        self.clock = 0
        self.connected = True
        self.candidate_connected = True
        self.candidate_generation = 1
        self.config_generation = 1
        self.spoolman_identity_matches = True
        self.before_apply = None
        self.deliver_after = 2
        self.drop_ack = False
        self.commands = []
        self._pending = None

    def candidate_current(self, spool):
        return (
            self.candidate_connected
            and spool.present
            and spool.generation == self.candidate_generation
            and spool.config_generation == self.config_generation
            and 0 <= self.clock - spool.observed_at <= 2
        )

    def read_status(self):
        if not self.connected:
            return None
        return self.status

    def submit(self, script, before, channel, spool):
        self.commands.append(script)
        assert script == f"SET_SPOOL_ID CHANNEL={channel} SPOOL_ID={spool.spool_id}"
        self._pending = (self.clock + self.deliver_after, before, channel, spool)
        if self.drop_ack:
            self.connected = False

    def step(self):
        self.clock += 1
        if not self._pending or self.clock < self._pending[0]:
            return
        _, before, channel, spool = self._pending
        self._pending = None
        if self.before_apply:
            self.before_apply(self)
        # The simulator can guard the actual apply. Current production
        # SET_SPOOL_ID has no equivalent conditional operation.
        now = replace(self.status, observed_at=self.clock)
        if not _safe_status(now, channel, self.clock):
            return
        if now.mapping != before.mapping or now.spool_ids != before.spool_ids:
            return
        if spool.config_generation != self.config_generation:
            return
        ids = list(now.spool_ids)
        ids[channel] = spool.spool_id
        self.status = replace(now, spool_ids=tuple(ids), afc_ids=tuple(ids))

    def refresh(self):
        self.step()
        self.status = replace(self.status, observed_at=self.clock)
        return self.read_status()


class Assignment:
    """One explicitly confirmed command, then read-only verification."""

    def __init__(self, simulator):
        if type(simulator) is not Simulator:
            raise TypeError("only the local in-memory simulator is supported")
        self.simulator = simulator
        self._expected = None
        self._submitted = False
        self._result = None

    def start(self, channel, spool, shown, *, confirmed):
        sim = self.simulator
        if self._submitted:
            return Result.REFUSED
        if (
            not confirmed
            or type(channel) is not int
            or not 0 <= channel < 4
            or type(spool.spool_id) is not int
            or spool.spool_id <= 0
            or spool.source != "card_uids"
            or not re.fullmatch(r"[0-9A-F]{14}", spool.uid)
            or not isinstance(shown, Status)
            or not 0 <= sim.clock - shown.observed_at <= 2
            or not sim.candidate_current(spool)
            or not sim.spoolman_identity_matches
            or not sim.inventory_complete
        ):
            return Result.REFUSED
        matches = [
            item for item in sim.spools
            if not item.archived and _uid_matches(item.card_uids, spool.uid)
        ]
        if len(matches) != 1 or matches[0].spool_id != spool.spool_id:
            return Result.REFUSED
        current = sim.refresh()
        if (
            not _safe_status(current, channel, sim.clock)
            or current.mapping != shown.mapping
            or current.spool_ids != shown.spool_ids
            or not sim.candidate_current(spool)
        ):
            return Result.REFUSED
        if current.spool_ids[channel] == spool.spool_id:
            return Result.ALREADY_ASSIGNED

        ids = list(current.spool_ids)
        ids[channel] = spool.spool_id
        self._expected = (current, tuple(ids), channel, spool.config_generation)
        self._submitted = True
        sim.submit(f"SET_SPOOL_ID CHANNEL={channel} SPOOL_ID={spool.spool_id}", current, channel, spool)
        return self.verify()

    def verify(self, polls=8):
        if self._expected is None:
            return self._result or Result.REFUSED
        sim = self.simulator
        before, expected, channel, config_generation = self._expected
        for _ in range(polls):
            current = sim.refresh()
            if current is None or current.observed_at <= before.observed_at:
                continue
            other_channels_unchanged = len(current.spool_ids) == 4 and all(
                current.spool_ids[i] == old for i, old in enumerate(before.spool_ids) if i != channel
            )
            if (
                current.mapping != before.mapping
                or not other_channels_unchanged
                or sim.config_generation != config_generation
                or len(current.reader_uids) != 4
                or not _empty_reader_uid(current.reader_uids[channel])
                or current.spool_ids[channel] not in (before.spool_ids[channel], expected[channel])
            ):
                self._result = Result.CONFLICT
                break
            if current.spool_ids == expected and current.afc_ids == expected:
                self._result = Result.CONFIRMED
                break
        if self._result is not None:
            self._expected = None
        return self._result or Result.UNKNOWN
