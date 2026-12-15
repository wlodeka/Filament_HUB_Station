"""Track physical trap queues on the MCU print clock."""
import logging
import math
import time
from bisect import bisect_left, insort

LOG = logging.getLogger("fhs-stock-bridge")

QUEUES = ('extruder', 'extruder1', 'extruder2', 'extruder3')
ACTIVE = {'printing', 'paused'}
TERMINAL = {'complete', 'cancelled', 'error'}
EPSILON = 1e-6
# One picosecond is far below the print-clock sampling interval. Also
# bound displacement, so a malformed velocity cannot hide a real move.
DURATION_ROUNDOFF = 1e-12


def segment(row):
    if not isinstance(row, (list, tuple)) or len(row) != 6:
        raise ValueError("expected six fields")
    start, duration, velocity, acceleration, position, direction = row
    if not all(isinstance(v, list) and v for v in (position, direction)):
        raise ValueError("empty or invalid position/direction")
    values = (start, duration, velocity, acceleration, *position, *direction)
    if not all(type(v) in (float, int) and math.isfinite(v) for v in values):
        raise ValueError("non-numeric or non-finite field")
    if duration < -DURATION_ROUNDOFF:
        raise ValueError("negative duration")
    if not duration and (velocity or acceleration or any(direction)):
        raise ValueError("non-stationary zero-duration row")
    end = start + duration
    v, a = direction[0] * velocity, direction[0] * acceleration
    delta = (v + .5 * a * duration) * duration
    if not all(math.isfinite(x) for x in (end, v, a, delta, position[0] + delta)):
        raise ValueError("non-finite trajectory")
    if duration < 0:
        if abs(v * duration) + abs(.5 * a * duration * duration) > EPSILON:
            raise ValueError("negative duration with significant displacement")
        # A degenerate velocity phase is not trapq_set_position. Leave the
        # previous endpoint intact so the next real move still checks it.
        LOG.debug("trapq roundoff t=%r dt=%r", start, duration)
        return None
    if duration and end == start:
        if abs(delta) > EPSILON:
            raise ValueError("unrepresentable motion time")
        return None
    return start, end, position[0], delta, v, a


def clip(move, lo, hi):
    start, _, x, _, v, a = move
    t = lo - start
    x += (v + .5 * a * t) * t
    v += a * t
    dt = hi - lo
    return lo, hi, x, (v + .5 * a * dt) * dt, v, a


class Motion:
    def __init__(self, ledger):
        self.ledger = ledger
        self.reset()

    def reset(self):
        self.session = None
        self.status = ''
        self.clock = None
        self.queued = None
        self.earliest = None
        self.intervals = []
        self.pending = [[] for _ in QUEUES]
        self.last = [None] * len(QUEUES)
        self.history = [[] for _ in QUEUES]
        self.evicted = [-math.inf] * len(QUEUES)
        self.committed = [None] * len(QUEUES)
        self.markers = [set() for _ in QUEUES]
        self.replay = {}
        self.unanchored = set()
        self.warnings = {}
        self.filename = ''
        self.reason = ''
        self.bindings = []
        self.drain = None
        self.activity = 0.0

    def disconnect(self, reason):
        if self.session is not None:
            if self.clock is not None:
                self.flush(self.clock - 3.0)
            self.ledger.finish(self.session, self.reason or reason)
        self.reset()

    def interrupted(self):
        # No durable cursor. Require overlap with the old tail on resubscribe.
        if self.session is not None:
            for e, move in enumerate(self.last):
                if move and move[1] > self.earliest:
                    if e in self.replay and move[1] > self.replay[e]:
                        self.reason = self.reason or f"E{e}: previous replay incomplete"
                    self.replay[e] = move[1]
                elif self.bindings[e][-1][1] is not None:
                    self.unanchored.add(e)
            self.activity = time.monotonic()

    def reject(self, e, why, row, prior=None):
        if self.session is not None:
            self.reason = self.reason or f"E{e}: {why}"
        now = time.monotonic()
        last, count = self.warnings.get((e, why), (-math.inf, 0))
        if now - last >= 30:
            LOG.warning("trapq E%d: %s row=%.320r prior=%.220r suppressed=%d",
                        e, why, row, prior, count)
            last, count = now, 0
        else:
            count += 1
        self.warnings[e, why] = last, count

    def feed(self, channel, rows):
        if not isinstance(rows, list):
            self.reject(channel, "invalid batch", rows)
            return
        for row in rows:
            try:
                move = segment(row)
                if move is not None:
                    self.accept(channel, move)
            except (ValueError, OverflowError) as exc:
                self.reject(channel, str(exc), row, self.last[channel])

    def accept(self, e, move):
        start, end = move[:2]
        history = self.history[e]
        if e in self.unanchored and start <= self.earliest:
            self.unanchored.remove(e)
        if self.session is not None and end < self.earliest:
            return
        if end <= self.evicted[e]:
            return  # sealed history cannot be billed again
        if start < self.evicted[e]:
            self.reject(e, "overlap beyond retained history", move)
            return
        i = bisect_left(history, (start,))
        if i and history[i-1][1] > start:
            i -= 1
        if start == end:
            # trapq_set_position resets the coordinate without extruding.
            if start in self.markers[e]:
                return
            self.markers[e].add(start)
            if i < len(history) and history[i][0] < start < history[i][1]:
                old = history[i]
                if old not in self.pending[e] and self.session is not None:
                    self.reject(e, "reset inside committed motion", move, old)
                    return
                history[i] = clip(old, old[0], start)
                if old in self.pending[e]:
                    self.pending[e][self.pending[e].index(old)] = history[i]
                self.last[e] = history[-1]
            return

        # A replay of the original longer move must not undo a reset.
        cut = min((t for t in self.markers[e] if start < t < end), default=end)
        if cut < end:
            end = cut
            move = clip(move, start, end)

        # Compare signed polynomials at the same origin. Insert only uncovered
        # intervals, including a prefix or hole arriving in a later batch.
        cursor = start
        pieces = []
        for j in range(i, len(history)):
            old = history[j]
            if old[0] >= end:
                break
            lo, hi = max(start, old[0]), min(end, old[1])
            if hi <= lo:
                continue
            if old[0] > cursor:
                pieces.append(clip(move, cursor, old[0]))
            # Adjacent phases can share a few ulps of print time.
            if hi - lo > 4 * math.ulp(float(hi)) or lo == start == old[0]:
                left, right = clip(old, lo, hi), clip(move, lo, hi)
                if any(not math.isclose(x, y, abs_tol=EPSILON, rel_tol=1e-9)
                       for x, y in zip(left[2:], right[2:])):
                    self.reject(e, "inconsistent overlap", move, old)
                    return
                if lo < self.replay.get(e, -math.inf) <= hi + EPSILON:
                    self.replay.pop(e)
            cursor = max(cursor, hi)
        if cursor < end:
            pieces.append(move if cursor == start else clip(move, cursor, end))
        for piece in pieces:
            if self.committed[e] and piece[0] < self.committed[e][1] - EPSILON:
                self.reject(e, "late motion before committed tail", piece, self.committed[e])
                continue
            if self.session is not None and piece[1] > self.earliest:
                if len(self.pending[e]) >= 16000:
                    self.reject(e, "pending buffer limit", piece)
                    return
                insort(self.pending[e], piece)
                self.activity = time.monotonic()
            insort(history, piece)
            self.last[e] = history[-1]
            if len(history) > 20000:
                self.evicted[e] = history[3999][1]
                del history[:4000]
                self.markers[e] = {t for t in self.markers[e] if t > self.evicted[e]}

    def update(self, status, filename, estimate, queued, clear, assignments, baselines):
        if not math.isfinite(estimate) or not math.isfinite(queued):
            raise ValueError("Invalid printer clock")
        if self.clock is not None and estimate < self.clock - .05:
            self.disconnect("Klipper clock restarted")
        if self.session is None and status in ACTIVE:
            self.session = self.ledger.start(filename, assignments, baselines)
            self.bindings = [[(-math.inf, assignments.get(e, {}).get('spool'))] for e in range(4)]
            self.filename = filename
            self.earliest = estimate if self.clock is None else max(self.clock, self.queued)
            self.reason = "First observation was mid-print" if self.clock is None or status == 'paused' else ""
            self.intervals = [(self.earliest, None)] if status == 'printing' else []
            self.replay.clear()
            self.unanchored.clear()
            self.committed = [None] * len(QUEUES)
            self.pending = [[move for move in buffer if move[1] > self.earliest]
                            for buffer in self.history]
            if any(t > self.earliest for t in self.evicted):
                self.reason = self.reason or "Initial queue exceeded history"
        if self.session is None:
            self.clock, self.queued, self.status = estimate, queued, status
            return
        if status in ACTIVE and filename != self.filename:
            self.disconnect("Print session changed before drain completed")
            self.update(status, filename, estimate, queued, clear, assignments, baselines)
            return
        if status == 'paused' and self.status == 'printing':
            start, _ = self.intervals[-1]
            self.intervals[-1] = (start, max(start, queued, self.queued or 0))
        elif status == 'printing' and self.status == 'paused':
            if self.drain is not None:
                self.disconnect('New print before terminal motion drained')
                return
            self.intervals.append((max(estimate, self.queued or 0), None))
        if status in ACTIVE and self.drain is not None:
            self.disconnect('New print before terminal motion drained')
            return
        if status in TERMINAL:
            if self.drain is None:
                self.drain = time.monotonic()
                self.activity = self.drain
            if queued > (self.queued or 0) + EPSILON:
                self.activity = time.monotonic()
            if self.intervals and self.intervals[-1][1] is None:
                start, _ = self.intervals[-1]
                if clear and estimate >= queued and time.monotonic() - self.activity >= 2.0:
                    self.intervals[-1] = (start, max(start, queued))
            if clear and estimate >= queued and time.monotonic() - self.activity >= 2.0:
                self.flush(estimate)
                missing = self.unanchored.union(self.replay)
                if missing:
                    self.reason = self.reason or f"Unverified trapq replay E{sorted(missing)}"
                if any(self.pending):
                    self.reason = self.reason or "Unexecuted motion at terminal drain"
                if status == 'error':
                    self.reason = self.reason or 'Print error; executed motion must be verified'
                self.ledger.finish(self.session, self.reason, status)
                self.session, self.drain = None, None
                self.intervals.clear()
                self.committed = [None] * len(QUEUES)
                self.replay.clear()
                self.unanchored.clear()
                self.pending = [[] for _ in QUEUES]
            elif time.monotonic() - self.drain > 45:
                self.disconnect("Terminal motion could not be drained")
        elif status not in ACTIVE:
            self.disconnect("Print left its lifecycle without a terminal state")
        self.clock, self.queued, self.status = estimate, queued, status

    def reassign(self, channel, spool, baseline, cut):
        if self.session is None:
            return
        boundaries = self.bindings[channel]
        if boundaries[-1][1] == spool:
            return
        cut = max(boundaries[-1][0], cut)
        self.ledger.splice(self.session, channel, len(boundaries), spool, baseline)
        boundaries.append((cut, spool))

    def flush(self, through):
        for channel, pending in enumerate(self.pending):
            totals = {}
            keep = []
            for segment_data in pending:
                start, end, position, move, velocity, acceleration = segment_data
                if end > through + EPSILON:
                    keep.append(segment_data)
                    continue
                previous = self.committed[channel]
                self.committed[channel] = segment_data
                for lower, upper in self.intervals:
                    if end <= lower or (upper is not None and start >= upper):
                        continue
                    if start < lower - EPSILON or (upper is not None and end > upper + EPSILON):
                        # A stationary interval cannot change the measured usage.
                        if velocity or acceleration:
                            self.reason = self.reason or "Motion straddled a print/pause boundary"
                        break
                    if (previous and previous[0] >= lower and
                            abs(position - previous[2] - previous[3]) > .05 and
                            not any(previous[1] - EPSILON <= t <= start + EPSILON
                                    for t in self.markers[channel])):
                        self.reject(channel, "discontinuous extrusion position", segment_data, previous)
                    boundaries = self.bindings[channel]
                    for part, (cut, spool) in enumerate(boundaries):
                        next_cut = boundaries[part + 1][0] if part + 1 < len(boundaries) else end
                        lo, hi = max(start, cut) - start, min(end, next_cut) - start
                        if hi <= lo:
                            continue
                        delta = velocity * (hi - lo) + .5 * acceleration * (hi**2 - lo**2)
                        if spool is None and abs(delta) > EPSILON:
                            self.reason = self.reason or f"E{channel}: motion without a spool"
                        totals[part] = totals.get(part, 0.) + delta
                    break
            self.pending[channel] = keep
            for part, delta in totals.items():
                self.ledger.add(self.session, channel, delta, part)
