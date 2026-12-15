"""FHS Stock Bridge API and background printer monitor."""
import asyncio
import json
import logging
import math
import os
import re
import secrets
from sqlite3 import Error as sqlite_error
import time
from contextlib import contextmanager
from urllib.parse import urlsplit

from aiohttp import ClientError, ClientResponseError, ClientSession, ClientTimeout, WSMsgType, web

from ledger import Ledger
from motion import ACTIVE, QUEUES, Motion

LOG = logging.getLogger("fhs-stock-bridge")
STATUS = ("/printer/objects/query?print_task_config&filament_detect&webhooks=state"
          "&toolhead=extruder,estimated_print_time,print_time"
          "&print_stats=state,filename,total_duration,print_duration&virtual_sdcard=is_active"
          "&pause_resume=is_paused&idle_timeout=state")
SAFE_VALUE = re.compile(r"[A-Za-z0-9][A-Za-z0-9_+. -]{0,47}")
# Cannot collide with a valid tag. Existing rows retain the NFC proof requirement.
MANUAL_ID = 'manual:id'
HEX_UID = re.compile(r"(?:[0-9A-F]{8}|[0-9A-F]{14})")
FIELDS = ("filament_vendor", "filament_type", "filament_sub_type", "filament_color_rgba")
EXPECTED_HEADER = ["time", "duration", "start_velocity", "acceleration", "start_position", "direction"]
ASSIGN_READBACK_SECONDS = 3.0
ASSIGN_POLL_SECONDS = 0.25


class Refused(ValueError):
    pass


def origin(raw):
    u = urlsplit(raw)
    if u.scheme not in ('http', 'https') or not u.hostname or u.username or u.password or (
            u.path not in ('', '/') or u.query or u.fragment):
        raise ValueError(f"Expected HTTP origin: {u.hostname or '(missing host)'}")
    return f"{u.scheme}://{u.netloc.lower()}"


def binding_uids(record):
    raw = record.get('extra', {}).get('card_uids', '')
    if not raw:
        return set()
    if not isinstance(raw, str):
        raise Refused('Unrecognized Spoolman card_uids format')
    value = json.loads(raw) if raw.startswith('"') else raw
    if not isinstance(value, str):
        raise Refused("Unrecognized Spoolman card_uids format")
    uids = {part.strip().replace(':', '').replace('-', '').upper()
            for part in value.split(',') if part.strip()}
    if not all(re.fullmatch(r'[0-9A-F]{8,32}', uid) for uid in uids):
        raise Refused("Malformed Spoolman card_uids")
    return uids


def spindle_metadata(spool, subtype):
    filament = spool['filament']
    vendor = filament.get('vendor') or {}
    fields = (vendor.get('name', ''), filament.get('material', ''), subtype)
    if not all(isinstance(value, str) and value == value.strip() and
               SAFE_VALUE.fullmatch(value) for value in fields):
        raise Refused("Vendor, material or subtype cannot be sent safely as one G-code value")
    color = filament.get('color_hex')
    if not isinstance(color, str) or not re.fullmatch(r"[a-fA-F0-9]{6}", color):
        raise Refused("Spoolman must provide one RGB color")
    return (*fields, color.upper() + 'FF')


def gcode_value(value):
    return f'"{value}"' if ' ' in value else value


def observed(status, channel):
    return tuple(status['print_task_config'][name][channel] for name in FIELDS)


def metadata_matches(status, channel, metadata):
    actual = observed(status, channel)
    return all(isinstance(v, str) for v in actual) and (
        tuple(v.casefold() for v in actual) == tuple(v.casefold() for v in metadata))


def is_idle(status):
    return (status['webhooks']['state'] == 'ready' and
            status['print_stats']['state'] in {'standby', 'complete', 'cancelled', 'error'} and
            status['idle_timeout']['state'] in {'Idle', 'Ready'} and
            status['virtual_sdcard']['is_active'] is False and
            status['pause_resume']['is_paused'] is False and
            status['toolhead']['estimated_print_time'] >= status['toolhead']['print_time'])


def channel_editable(status, channel):
    task = status['print_task_config']
    return task['filament_edit'][channel] is True and task['filament_official'][channel] is False


def remaining_weight(record):
    value = record.get('remaining_weight')
    if type(value) not in (int, float) or not math.isfinite(value):
        raise Refused("Spoolman did not report a finite remaining weight")
    return value


class Bridge:
    def __init__(self, http):
        self.http = http
        self.printer = origin(os.environ['U1_URL'])
        self.spoolman = origin(os.environ['SPOOLMAN_URL'])
        self.fhs_inventory = origin(os.environ.get('FHS_SPOOLMAN_URL', self.spoolman))
        self.stock_version = os.environ.get('STOCK_MOONRAKER_VERSION', '2.2.0')
        self.subtype = os.environ.get('U1_FILAMENT_SUBTYPE', 'Basic')
        self.diagnostic = os.environ.get('FHS_SETTLEMENT', 'auto') not in ('auto', 'enabled')
        self.ledger = Ledger(os.environ.get('FHS_DB', '/data/bridge.db'),
                             json.dumps([self.printer, self.spoolman]), self.diagnostic)
        self.prepared = {}
        self.changed_channels = {}
        self.motion = Motion(self.ledger)
        self.lock = asyncio.Lock()
        self.status = None
        self.error = "Connecting"
        self.last_status = 0.0
        self.stream_ok = False
        self.stock_ok = False
        self.environment = 'waiting'
        self.listener = None
        self.last_stream_warning = -math.inf
        self.monitoring = False
        self.inventory_ok = False
        self.last_stock = 0.0
        self.last_print_duration = None

    async def request(self, base, path, method='GET', payload=None):
        api_key = os.environ.get('U1_API_KEY') if base == self.printer else None
        headers = {'X-Api-Key': api_key} if api_key else None
        sent = False

        async def send_once(request, handler):
            nonlocal sent
            if sent:
                raise Refused("Automatic replay of a write was blocked")
            sent = True
            return await handler(request)

        kwargs = {'middlewares': (send_once,)} if method != 'GET' else {}
        async with self.http.request(method, base + path, json=payload, headers=headers,
                                     allow_redirects=False, **kwargs) as response:
            if response.status >= 400 and path == '/printer/gcode/script':
                try:
                    error = (await response.json(content_type=None)).get('error', {})
                    message = error.get('message', '') if isinstance(error, dict) else str(error)
                except (ValueError, ClientError, AttributeError):
                    message = ''
                raise Refused(' '.join(message.split())[:180] or f"Moonraker HTTP {response.status}")
            response.raise_for_status()
            if response.status >= 300:
                raise Refused("Redirects are disabled")
            return await response.json()

    def suspend(self, environment):
        if self.environment != environment:
            LOG.info("Bridge suspended (%s)", environment)
        self.environment = environment
        self.stock_ok = False
        self.prepared.clear()
        if self.listener:
            self.listener.cancel()
            self.listener = None
        # A temporary outage may recover by the existing trapq replay.
        # Never join fragments across different printer environments.
        if environment in ('native', 'unknown'):
            self.motion.disconnect("Stock firmware proof lost")
            self.last_print_duration = None
            self.changed_channels.clear()

    async def verify_stock(self):
        try:
            info = (await self.request(self.printer, '/server/info'))['result']
            cfg = (await self.request(self.printer, '/server/config'))['result']['config']
            objects = (await self.request(self.printer, '/printer/objects/list'))['result']['objects']
            components = info['components'], info['failed_components']
            version = info['moonraker_version']
            if (not isinstance(cfg, dict) or not isinstance(version, str) or
                    not all(isinstance(v, list) and all(isinstance(k, str) and k.strip() for k in v)
                            for v in (*components, objects))):
                raise Refused("Invalid stock component list")
            names = [x.strip().lower() for x in [*cfg, *components[0], *components[1], *objects]]
        except (ClientError, TimeoutError, OSError):
            self.suspend('waiting')
            raise
        except (KeyError, TypeError, ValueError, AttributeError) as exc:
            self.suspend('unknown')
            raise Refused("Incomplete stock firmware proof") from exc
        if ('paxx12' in version.lower() or
                any(name.startswith(('spoolman', 'spoollink', 'afc', 'paxx12')) for name in names)):
            self.suspend('native')
            raise Refused("Native integration detected")
        if (not version.strip() or version.removeprefix('v') != self.stock_version.removeprefix('v') or
                not {'print_task_config', 'filament_detect'}.issubset(objects)):
            self.suspend('unknown')
            raise Refused("Stock firmware proof failed")
        if not self.stock_ok:
            LOG.info("Stock confirmed (%s)", 'observe' if self.diagnostic else 'auto')
        self.environment = 'stock'
        self.stock_ok = True
        self.last_stock = time.monotonic()

    async def printer_status(self):
        return (await self.request(self.printer, STATUS))['result']['status']

    async def spool(self, spool_id):
        record = await self.request(self.spoolman, f'/api/v1/spool/{spool_id}')
        if record['id'] != spool_id or record['archived'] is not False:
            raise Refused("Spool unavailable or archived")
        return record

    async def unique_binding(self, spool_id, uid):
        match = []
        for offset in range(0, 100000, 50):
            page = await self.request(self.spoolman, '/api/v1/spool?allow_archived=true'
                                      f'&sort=id:asc&limit=50&offset={offset}')
            if not isinstance(page, list) or len(page) > 50:
                raise Refused("Invalid spool list page")
            match.extend(row['id'] for row in page if uid in binding_uids(row))
            if len(page) < 50:
                break
        if match != [spool_id]:
            raise Refused("NFC tag is not uniquely linked to the requested spool")
        record = await self.spool(spool_id)
        if uid not in binding_uids(record):
            raise Refused("NFC binding changed during verification")
        return record

    def verify_inventory(self, raw):
        if not isinstance(raw, str) or origin(raw) != self.fhs_inventory:
            raise Refused("FHS is using a different Spoolman origin")

    async def prepare(self, body, client):
        e, spool = body['channel'], body['spool_id']
        manual = body.get('manual') is True
        uid = body.get('uid')
        if manual and 'uid' in body:
            raise Refused("Choose either manual ID or NFC")
        if manual:
            uid = MANUAL_ID
        if type(e) is not int or e not in range(4) or type(spool) is not int or spool <= 0 or (
                not manual and (not isinstance(uid, str) or not HEX_UID.fullmatch(uid) or int(uid, 16) == 0)):
            raise Refused("Invalid channel, spool ID or UID")
        self.verify_inventory(body.get('inventory'))
        async with self.lock:
            await self.verify_stock()
            assignments = self.ledger.assignments()
            if any(row['spool'] == spool for i, row in assignments.items() if i != e):
                raise Refused("Spool is already assigned to another physical head")
            if manual and body.get('previous_spool_id') != assignments.get(e, {}).get('spool', 0):
                raise Refused("Channel assignment changed")
            record = await self.spool(spool) if manual else await self.unique_binding(spool, uid)
            values = spindle_metadata(record, self.subtype)
            status = await self.printer_status()
            if status['webhooks']['state'] != 'ready':
                raise Refused("Klipper not ready")
            token = secrets.token_hex(16)
            self.prepared[e] = (token, client, time.monotonic() + 4, e, spool, uid, values, record.get('remaining_weight'))
            return {'token': token}

    async def assign(self, body, client):
        async with self.lock:
            prepared = next((p for p in self.prepared.values() if p[0] == body.get('token')), None)
            if not prepared or client != prepared[1] or time.monotonic() > prepared[2]:
                raise Refused("Assignment authorization expired")
            _, _, deadline, e, spool, uid, values, baseline = prepared
            del self.prepared[e]
            await self.verify_stock()
            if uid == MANUAL_ID:
                record = await self.spool(spool)
                if spindle_metadata(record, self.subtype) != values:
                    raise Refused("Spool changed during confirmation")
                baseline = record.get('remaining_weight')
            assignments = self.ledger.assignments()
            if any(row['spool'] == spool for i, row in assignments.items() if i != e):
                raise Refused("Spool is already assigned to another physical head")
            status = await self.printer_status()
            if time.monotonic() > deadline or not self.stock_ok or status['webhooks']['state'] != 'ready':
                raise Refused("Klipper not ready")
            tool = status['toolhead']
            cut = max(tool['estimated_print_time'], tool['print_time'])
            if self.motion.session is None and status['print_stats']['state'] in ACTIVE:
                stats = status['print_stats']
                self.motion.update(stats['state'], stats['filename'], tool['estimated_print_time'],
                                   tool['print_time'], False, assignments, {})
                self.motion.reason = "Print start coincided with a spool change"
            self.ledger.intent(e, spool, uid, values)
            if not metadata_matches(status, e, values):
                vendor, material, subtype, rgba = map(gcode_value, values)
                cmd = (f'SET_PRINT_FILAMENT_CONFIG CONFIG_EXTRUDER={e} VENDOR={vendor} '
                       f'FILAMENT_TYPE={material} FILAMENT_SUBTYPE={subtype} FILAMENT_COLOR_RGBA={rgba}')
                try:
                    reply = await self.request(self.printer, '/printer/gcode/script', 'POST',
                                               {'script': cmd})
                    if not isinstance(reply, dict) or reply.get('result') != 'ok':
                        LOG.warning("Assign E%d returned an unexpected acknowledgement; checking U1 readback", e)
                    status = await self.verify_assignment_readback(e, values)
                except Exception:
                    if self.motion.session is not None:
                        self.motion.reason = self.motion.reason or f"E{e}: spool change unconfirmed"
                    LOG.exception("Assign E%d spool #%d uncertain; newer Assign may replace it", e, spool)
                    raise
            loaded = self.filament_loaded(status, e)
            self.ledger.assigned(e, loaded is True)
            self.motion.reassign(e, spool, baseline, cut)
            self.changed_channels.pop(e, None)
            self.status = status
            self.last_status = time.monotonic()
            LOG.info("Assigned E%d to spool #%d", e, spool)
            return {'ok': True, 'channel': e, 'spool_id': spool}

    async def verify_assignment_readback(self, channel, expected):
        last = "no complete printer status"
        try:
            async with asyncio.timeout(ASSIGN_READBACK_SECONDS):
                while True:
                    try:
                        status = await self.printer_status()
                        if status['webhooks']['state'] != 'ready':
                            raise Refused("Klipper not ready")
                        matches = metadata_matches(status, channel, expected)
                    except Refused:
                        raise
                    except (ClientError, TimeoutError, ValueError, TypeError, KeyError, IndexError):
                        last = "no complete printer status"
                    else:
                        if matches:
                            return status
                        last = "filament metadata differs from the requested values"
                    await asyncio.sleep(ASSIGN_POLL_SECONDS)
        except TimeoutError:
            raise Refused(f"Assign readback timed out: {last}") from None

    async def reconcile(self, body):
        async with self.lock:
            await self.verify_stock()
            status = await self.printer_status()
            if not is_idle(status) or self.motion.session is not None:
                raise Refused("Printer is busy")
            pending = [row for row in self.ledger.intents() if row['channel'] == body.get('channel')]
            if (len(pending) != 1 or type(body.get('channel')) is not int or
                    body.get('spool_id', pending[0]['spool']) != pending[0]['spool']):
                raise Refused("No matching assignment intent")
            row = pending[0]
            if body.get('action') == 'accept':
                if row['uid'] == MANUAL_ID:
                    record = await self.spool(row['spool'])
                    if list(spindle_metadata(record, self.subtype)) != json.loads(row['metadata']):
                        raise Refused("Spool changed during confirmation")
                else:
                    await self.unique_binding(row['spool'], row['uid'])
                # UID validation can involve several HTTP calls. Re-read the
                # printer before committing rather than use the initial status.
                status = await self.printer_status()
                if not self.stream_ok or self.motion.session is not None or not is_idle(status):
                    raise Refused("Printer is busy or monitor is unavailable")
                if not channel_editable(status, row['channel']) or not metadata_matches(
                        status, row['channel'], json.loads(row['metadata'])):
                    raise Refused("Metadata does not match the saved intent or channel is protected")
                self.ledger.assigned(row['channel'], self.filament_loaded(status, row['channel']) is True)
                LOG.info("Reconciled E%d spool #%d from U1 readback", row['channel'], row['spool'])
                return {'ok': True, 'channel': row['channel'], 'spool_id': row['spool']}
            elif body.get('action') == 'clear':
                # Neither binding can be assumed after an uncertain command.
                with self.ledger.db:
                    self.ledger.db.execute("DELETE FROM assignment WHERE channel=?", (row['channel'],))
                    self.ledger.clear_intent(row['channel'])
            else:
                raise Refused("Expected accept or clear")
            return {'ok': True}

    async def correct(self, body):
        self.verify_inventory(body.get('inventory'))
        spool = body['spool_id']
        value = body['remaining_weight']
        if type(spool) is not int or spool <= 0 or type(value) not in (int, float) or (
                not math.isfinite(value) or value < 0):
            raise Refused("Invalid weight correction")
        async with self.lock:
            await self.verify_stock()
            await self.spool(spool)
            payload = {'remaining_weight': value}
            if isinstance(body.get('last_used'), str):
                payload['last_used'] = body['last_used']
            gross = body.get('gross_weight')
            if gross is not None and (type(gross) not in (float, int) or not math.isfinite(gross)
                                      or gross < 0):
                raise Refused("Invalid gross weight")
            self.ledger.correction_started(spool)
            result = None
            if gross is not None:
                try:
                    result = await self.request(self.spoolman, f'/api/v1/spool/{spool}/measure',
                                                'PUT', {'weight': gross})
                except ClientResponseError as exc:
                    if exc.status not in {404, 405, 501}:
                        raise
            if result is None:
                result = await self.request(self.spoolman, f'/api/v1/spool/{spool}', 'PATCH', payload)
            if result.get('id') != spool or abs(remaining_weight(result) - value) > .55:
                raise Refused("Weight correction could not be verified")
            self.ledger.correction_done(spool)
            return {'ok': True}

    async def settle(self):
        if self.diagnostic or not self.monitoring or self.motion.session is not None:
            return
        if not self.status or not is_idle(self.status):
            return
        groups = {}
        for row in self.ledger.pending():
            groups.setdefault((row['session'], row['spool']), []).append(row)
        for (session, spool), rows in groups.items():
            total = sum(row['net_mm'] for row in rows)
            if total <= 0.00001:
                for row in rows:
                    self.ledger.state(row, 'empty')
                continue
            if (any(type(row['baseline']) not in (int, float) for row in rows) or
                    self.ledger.unresolved(spool, session)):
                for row in rows:
                    self.ledger.state(row, 'review')
                continue
            try:
                await self.verify_stock()
                before = await self.spool(spool)
            except (ClientError, TimeoutError, Refused, ValueError, KeyError) as exc:
                LOG.warning("Settlement preflight deferred: %s", exc)
                return
            status = await self.printer_status()
            if not is_idle(status) or not self.stream_ok:
                return
            if any(abs(remaining_weight(before) - row['baseline']) > .05 for row in rows):
                for row in rows:
                    self.ledger.state(row, 'review')
                continue
            if not self.ledger.claim_group(rows):
                continue
            try:
                result = await self.request(self.spoolman, f'/api/v1/spool/{spool}/use',
                                            'PUT', {'use_length': total})
                if result.get('id') != spool:
                    raise Refused("Unexpected response from Spoolman")
            except Exception:
                for row in rows:
                    self.ledger.state(row, 'review')
                LOG.exception("Settlement uncertain for session %d spool #%d; no replay", session, spool)
            else:
                for row in rows:
                    self.ledger.state(row, 'billed', row['net_mm'])
                LOG.info("Settled session %d spool #%d: %.3f mm", session, spool, total)

    @staticmethod
    def filament_loaded(status, channel):
        present = status['print_task_config'].get('filament_exist', [])
        return present[channel] if len(present) > channel and type(present[channel]) is bool else None

    def sync_assignments(self, status):
        tool = status['toolhead']
        cut = max(tool['estimated_print_time'], tool['print_time'])
        for e, row in self.ledger.assignments().items():
            loaded = self.filament_loaded(status, e)
            if loaded is None:
                self.changed_channels.pop(e, None)
                continue
            differs = loaded and not metadata_matches(status, e, json.loads(row['metadata']))
            if not differs and loaded and not row['loaded']:
                self.ledger.confirm_loaded(e)
            if not (differs or (not loaded and row['loaded'])):
                self.changed_channels.pop(e, None)
                continue
            count = self.changed_channels.get(e, 0) + 1
            if count < 2:
                self.changed_channels[e] = count
                continue
            LOG.info("E%d local association cleared after U1 %s", e,
                     "metadata changed" if differs else "unload")
            self.motion.reassign(e, None, None, cut)
            self.ledger.unload(e)
            self.changed_channels.pop(e, None)

    async def poll(self):
        async with self.lock:
            if time.monotonic() - self.last_stock > 10 or not self.stock_ok:
                await self.verify_stock()
            status = await self.printer_status()
            if status['webhooks']['state'] != 'ready':
                raise Refused("Klipper not ready")
            previous = self.last_status
            prior_stats = self.status.get("print_stats", {}) if self.status else {}
            self.status = status
            self.last_status = time.monotonic()
            if self.motion.session is not None and self.last_status - previous > 3:
                # A slow poll alone does not lose trapq. Two independent
                # counters must agree that no pause was missed.
                current = status['print_stats']
                elapsed = self.last_status - previous
                uninterrupted = (self.stream_ok and not self.motion.replay and
                    prior_stats.get('state') == current['state'] == 'printing' and
                    prior_stats.get('filename') == current['filename'] and
                    all(type(stats.get(key)) in (int, float)
                        for stats in (prior_stats, current)
                        for key in ('total_duration', 'print_duration')))
                if uninterrupted:
                    total = current['total_duration'] - prior_stats['total_duration']
                    printed = current['print_duration'] - prior_stats['print_duration']
                    uninterrupted = abs(total - elapsed) < .5 and abs(total - printed) < .05
                if not uninterrupted:
                    self.motion.reason = self.motion.reason or "Print status sampling was interrupted"
                else:
                    LOG.debug("Continuous print across %.2f s poll delay", elapsed)
            self.error = ''
            self.monitoring = True
            stats = status['print_stats']
            duration = stats.get('total_duration')
            if (self.motion.session is not None and stats['state'] in ACTIVE and
                    type(duration) in (float, int) and self.last_print_duration is not None and
                    duration + .5 < self.last_print_duration):
                self.motion.disconnect('Print duration restarted before account closure')
            self.last_print_duration = duration if type(duration) in (float, int) else None
            tool = status['toolhead']
            self.sync_assignments(status)
            assignments = self.ledger.assignments()
            baselines = {}
            if self.motion.session is None and stats['state'] in ACTIVE:
                for e, row in assignments.items():
                    try:
                        record = await self.spool(row['spool'])
                        if (row['uid'] == MANUAL_ID or row['uid'] in binding_uids(record)) and metadata_matches(
                                status, e, json.loads(row['metadata'])) and not any(
                                    intent['channel'] == e for intent in self.ledger.intents()):
                            baselines[e] = remaining_weight(record)
                    except (ClientError, TimeoutError, Refused, ValueError, KeyError):
                        LOG.warning("Missing or inconsistent print baseline for E%d", e)
            # Capture pre-move idle separately from terminal drain.
            clear = (status['virtual_sdcard']['is_active'] is False and
                     status['idle_timeout']['state'] in {'Ready', 'Idle'})
            tracking = self.motion.session is not None
            if not self.stream_ok and stats['state'] in ('complete', 'cancelled', 'error'):
                # Give a reconnect time to deliver the final replay.
                clear = False
            self.motion.update(stats['state'], stats['filename'], tool['estimated_print_time'],
                               tool['print_time'], clear, assignments, baselines)
            if self.motion.session is not None and stats['state'] in ACTIVE:
                if not tracking and not self.stream_ok:
                    self.motion.reason = self.motion.reason or "No telemetry at print start"
                if not tracking and previous and self.last_status - previous > 3:
                    self.motion.reason = self.motion.reason or 'Print start was not observed continuously'
                if self.stream_ok:
                    self.motion.flush(tool['estimated_print_time'] - 3.0)
            if time.monotonic() - self.inventory_checked > 20:
                self.inventory_checked = time.monotonic()
                try:
                    await self.request(self.spoolman, '/api/v1/info')
                    self.inventory_ok = True
                except (ClientError, TimeoutError, Refused, ValueError):
                    self.inventory_ok = False
            if time.monotonic() - self.last_settle > 5:
                self.last_settle = time.monotonic()
                await self.settle()

    async def stream(self):
        headers = {}
        if key := os.environ.get('U1_API_KEY'):
            headers['X-Api-Key'] = key
        async with self.http.ws_connect(self.printer + '/klippysocket', headers=headers,
                                        heartbeat=10, max_msg_size=2**20) as ws:
            waiting = set(range(210, 214))
            for e, name in enumerate(QUEUES):
                await ws.send_json({'id': 210 + e, 'method': 'motion_report/dump_trapq',
                                    'params': {'name': name,
                                               'response_template': {'method': f'trapq_e{e}'}}})
            started = time.monotonic()
            while True:
                timeout = max(.01, 5 - (time.monotonic() - started)) if waiting else None
                msg = await ws.receive(timeout=timeout)
                if msg.type not in {WSMsgType.TEXT, WSMsgType.BINARY}:
                    raise Refused("Klipper WebSocket disconnected")
                packet = json.loads(msg.data)
                if packet.get('id') in waiting:
                    if packet.get('result', {}).get('header') != EXPECTED_HEADER:
                        raise Refused("Unexpected trapq schema or subscription denied")
                    waiting.remove(packet['id'])
                    self.stream_ok = not waiting
                    if self.stream_ok and self.motion.session is not None:
                        self.motion.activity = time.monotonic()
                method = packet.get('method', '')
                if method in {f'trapq_e{i}' for i in range(4)}:
                    self.motion.feed(int(method[-1]), packet['params']['data'])

    async def listen(self):
        try:
            await self.stream()
        except Exception as exc:
            if time.monotonic() - self.last_stream_warning >= 30:
                LOG.warning("Telemetry interrupted: %r", exc)
                self.last_stream_warning = time.monotonic()
        finally:
            if self.stream_ok:
                self.motion.interrupted()
            self.stream_ok = False
            # A reboot may have replaced STOCK. Recheck before resubscribing.
            self.last_stock = -100.

    async def monitor(self):
        self.inventory_checked = self.last_settle = -100.
        warned = -math.inf
        try:
            while True:
                try:
                    await self.poll()
                    if (self.stock_ok and self.last_stock >= 0 and
                            (self.listener is None or self.listener.done())):
                        self.listener = asyncio.create_task(self.listen())
                except Exception as exc:
                    if self.stock_ok:
                        self.suspend('waiting')
                    self.monitoring = False
                    self.error = str(exc)
                    if self.environment != 'native' and time.monotonic() - warned >= 30:
                        LOG.warning("Printer poll failed: %r", exc)
                        warned = time.monotonic()
                await asyncio.sleep(.5 if self.stock_ok else 3)
        finally:
            if self.listener:
                self.listener.cancel()
                await asyncio.gather(self.listener, return_exceptions=True)
            self.motion.disconnect("Bridge stopped")

    def snapshot(self, legacy=False):
        fresh = self.monitoring and self.stock_ok and (
            self.status and time.monotonic() - self.last_status < 4)
        mode = {'environment': self.environment,
                'accounting_active': bool(fresh and self.stream_ok and not self.diagnostic)}
        if not fresh:
            return {**mode, 'online': False, 'bridge_online': True, 'printer_online': False,
                    'error': self.error or 'Waiting for fresh stock data'}
        status = self.status
        task = status['print_task_config']
        assignments = self.ledger.assignments()
        channels = []
        for e in range(4):
            row = assignments.get(e)
            loaded = self.filament_loaded(status, e)
            vendor, material, _, rgba = observed(status, e)
            verified = not row or metadata_matches(status, e, json.loads(row['metadata']))
            channels.append({
                'spool_id': row['spool'] if row else 0,
                'editable': True, 'verified': verified, 'loaded': loaded,
                'vendor': vendor if loaded is not False and vendor not in ('NONE', '') else '',
                'material': material if loaded is not False and material not in ('NONE', '') else '',
                'color': rgba[:6] if loaded is not False and isinstance(rgba, str) else '',
            })
        idle = is_idle(status)
        pending = bool(self.ledger.intents())
        draining = self.motion.session is not None
        can_assign = idle and not draining and not pending
        return {**mode, 'online': True, 'bridge_online': True, 'printer_online': True,
                'inventory': self.inventory_ok, 'channels': channels,
                # Old GUITION builds use idle as their entire assignment gate.
                'idle': can_assign if legacy else idle, 'printer_idle': idle,
                'assign_ready': self.inventory_ok,
                'assignment_pending': pending, 'motion_pending': draining,
                'motion_online': self.stream_ok,
                'active': QUEUES.index(status['toolhead']['extruder'])
                if status['toolhead']['extruder'] in QUEUES else -1,
                'state': status['print_stats']['state'], 'observe': self.diagnostic,
                'tools': task.get('extruder_map_table', [])[:4]}


@contextmanager
def volume_owner(db_path):
    with open(db_path + '.owner', 'a+b') as handle:
        if os.name == 'nt':
            import msvcrt
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


BRIDGE_KEY = web.AppKey('bridge', Bridge)


def create_app():
    clients = {x.strip() for x in os.environ['FHS_CLIENT_IPS'].split(',') if x.strip()}
    if not clients:
        raise ValueError("Configure at least one trusted client address")
    @web.middleware
    async def auth(request, handler):
        if request.remote not in clients:
            raise web.HTTPForbidden()
        try:
            return await handler(request)
        except (ValueError, KeyError, TypeError, IndexError) as exc:
            return web.json_response({'ok': False, 'error': str(exc)}, status=409)
        except (ClientError, TimeoutError, sqlite_error) as exc:
            LOG.warning("Bridge operation failed: %s", exc)
            return web.json_response({'ok': False, 'error': 'Upstream or database operation failed'},
                                     status=502)

    app = web.Application(middlewares=[auth], client_max_size=4096)
    async def lifetime(application):
        with volume_owner(os.environ.get('FHS_DB', '/data/bridge.db')):
            async with ClientSession(timeout=ClientTimeout(total=4)) as client:
                service = Bridge(client)
                application[BRIDGE_KEY] = service
                monitor = asyncio.create_task(service.monitor())
                try:
                    yield
                finally:
                    monitor.cancel()
                    await asyncio.gather(monitor, return_exceptions=True)
                    service.ledger.db.close()

    async def diagnostics(request):
        service = request.app[BRIDGE_KEY]
        return web.json_response({'status': service.snapshot(), 'error': service.error,
                                  'intents': service.ledger.intents(), 'ledger': service.ledger.recent()})

    async def status(request):
        legacy = request.query.get('schema') != '2'
        return web.json_response(request.app[BRIDGE_KEY].snapshot(legacy=legacy))

    async def prepare(request):
        return web.json_response(await request.app[BRIDGE_KEY].prepare(await request.json(), request.remote))

    async def assign(request):
        return web.json_response(await request.app[BRIDGE_KEY].assign(await request.json(), request.remote))

    async def correct(request):
        return web.json_response(await request.app[BRIDGE_KEY].correct(await request.json()))

    async def reconcile(request):
        return web.json_response(await request.app[BRIDGE_KEY].reconcile(await request.json()))

    app.cleanup_ctx.append(lifetime)
    app.add_routes([web.get('/v1/status', status), web.get('/v1/diagnostics', diagnostics),
                    web.post('/v1/assign/prepare', prepare), web.post('/v1/assign', assign),
                    web.post('/v1/weight', correct),
                    web.post('/v1/reconcile', reconcile)])
    return app


if __name__ == '__main__':
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(levelname)s %(message)s')
    web.run_app(create_app(), host='0.0.0.0', port=8095)
