from asyncio import create_task, gather, sleep, wait_for
import json
from copy import deepcopy
import os
import struct
import sqlite3
import tempfile
import time
import unittest
from unittest.mock import patch

from aiohttp import ClientError, ClientSession, ClientTimeout, web
from aiohttp.test_utils import TestServer

from bridge import Bridge, EXPECTED_HEADER, Refused, binding_uids, create_app, spindle_metadata
from ledger import Ledger
from motion import Motion, segment

UID = '04F594A47E2681'


def print_status(state='standby', clock=100, queued=99):
    return {'webhooks': {'state': 'ready'}, 'print_stats': {'state': state, 'filename': 'test.gcode'},
            'idle_timeout': {'state': 'Ready'}, 'virtual_sdcard': {'is_active': False},
            'pause_resume': {'is_paused': False},
            'toolhead': {'extruder': 'extruder', 'estimated_print_time': clock, 'print_time': queued},
            'print_task_config': {'filament_vendor': ['NONE'] * 4, 'filament_type': ['NONE'] * 4,
                                  'filament_sub_type': ['NONE'] * 4, 'filament_color_rgba': ['FFFFFFFF'] * 4,
                                  'filament_edit': [True] * 4, 'filament_official': [False] * 4}}


def spool():
    return {'id': 59, 'archived': False, 'remaining_weight': 204.0,
            'extra': {'card_uids': json.dumps(UID)},
            'filament': {'vendor': {'name': 'Jayo'}, 'material': 'PETG', 'color_hex': '004FA6'}}


def row(start, position, velocity=5):
    return [start, 1, abs(velocity), 0, [position, 0, 0], [1 if velocity >= 0 else -1, 0, 0]]


class MotionTest(unittest.TestCase):
    def setUp(self):
        self.ledger = Ledger(':memory:', 'dummy')
        self.addCleanup(self.ledger.db.close)
        self.motion = Motion(self.ledger)
        self.mapping = {0: {'spool': 59}, 2: {'spool': 60}}

    def update(self, state, estimate, queued, clear=True):
        self.motion.update(state, 'test.gcode', estimate, queued, clear,
                           self.mapping, {0: 204, 2: 100})

    def test_beta4_negative_roundoff_is_not_a_reset(self):
        for dt in (-2.7526653149776866e-18, -2.955442991207578e-19,
                   -1.7717392664134233e-18, -1.27134137123839e-18, -1e-12):
            self.assertIsNone(segment([101, dt, 3, -300, [5, 0, 0], [1, 0, 0]]))
        for bad in (-1.01e-12, -.001, float('nan'), float('inf')):
            with self.assertRaises(ValueError):
                segment([101, bad, 3, -300, [5], [1]])
        with self.assertRaises(ValueError):
            segment([101, -1e-12, 1e10, 0, [5], [1]])
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        self.motion.feed(0, [row(100, 0), [101, -1e-18, 5, 0, [5], [1]], row(101, 105)])
        self.assertFalse(self.motion.markers[0])
        with self.assertLogs('fhs-stock-bridge'):
            self.motion.flush(103)
        self.assertIn('discontinuous', self.motion.reason)

    def test_signed_delta(self):
        self.assertEqual(segment([5, 2, 4, 1, [0], [-1]])[3], -10)

    def test_initial_batch_dedup_two_heads_pause_and_cancel(self):
        self.update('standby', 99, 99)
        self.motion.feed(0, [row(95, 0), row(100, 5)])
        self.update('printing', 100.1, 102, False)
        self.motion.feed(0, [row(100, 5), row(101, 10, -2)])
        self.motion.feed(2, [row(101, 0)])
        self.update('paused', 104, 102, False)
        self.motion.feed(0, [row(104, 8, 11)])
        self.update('printing', 106, 108, False)
        self.motion.feed(0, [row(107, 19, 3)])
        self.update('cancelled', 107.5, 108)
        self.motion.feed(2, [row(108, 5, 2)])
        self.update('cancelled', 108, 109)
        self.assertIsNotNone(self.motion.session)
        self.motion.activity -= 3
        self.update('cancelled', 112, 109)
        usage = {r['channel']: r for r in self.ledger.recent()}
        self.assertEqual((usage[0]['net_mm'], usage[2]['net_mm']), (6, 7))
        self.assertEqual(usage[0]['status'], 'pending')

    def test_spool_change_splits_segment_with_acceleration(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        self.motion.reassign(0, 60, 222, 101)
        self.motion.feed(0, [[100, 2, 0, 2, [0], [1]]])
        self.motion.flush(103)
        rows = [r for r in self.ledger.recent() if r['channel'] == 0]
        self.assertEqual([(r['spool'], r['net_mm']) for r in rows], [(59, 1), (60, 3)])

    def test_replay_overlaps_fragments_reset_and_splice(self):
        self.mapping = {e: {'spool': n} for e, n in enumerate((57, 46, 1, 33))}
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        for e in range(4):
            self.motion.feed(e, [row(100, 0, e+1)] * 2)
        self.motion.flush(101)
        self.motion.reassign(0, 60, 200, 102)
        marker = [101, 0, 0, 0, [0, 0, 0], [0, 0, 0]]
        self.motion.feed(0, [marker, [101, 1, 0, 2, [0], [1]]])
        self.motion.interrupted()
        self.update('printing', 101, 104)
        for e in range(4):
            self.motion.feed(e, [row(100, 0, e+1)])
        self.motion.feed(0, [marker, [101.5, 1, 1, 2, [.25], [1]],
                             [101, 2, 0, 2, [0], [1]], row(103, 4, -1)])
        self.motion.feed(1, [[101.5, .5, 2, 0, [3], [1]], row(101, 2, 2)])
        self.update('complete', 105, 104)
        self.motion.activity -= 3
        self.update('complete', 106, 104)
        rows = self.ledger.recent()
        self.assertEqual(len({r['id'] for r in rows}), 1)
        self.assertEqual({r['phase'] for r in rows}, {'closed'})
        self.assertEqual([(r['spool'], r['net_mm']) for r in rows],
                         [(57, 2), (60, 2), (46, 4), (1, 3), (33, 4)])

    def test_invalid_and_conflicting_rows_preserve_session(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        sid = self.motion.session
        with self.assertLogs('fhs-stock-bridge') as log:
            self.motion.feed(0, [row(100, 0), row(100, 0, 6)] +
                             [[100, -1, 1, 0, [0], [1]]] * 4 + [row(101, 5)])
        self.assertEqual(len(log.output), 2)
        self.assertEqual(self.motion.session, sid)
        self.update('complete', 105, 103)
        self.motion.activity -= 3
        self.update('complete', 106, 103)
        first = self.ledger.recent()[0]
        self.assertEqual((first['net_mm'], first['phase']), (10, 'review'))

    def test_reset_truncates_pending_move_even_after_replay(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        marker = [100.5, 0, 0, 0, [8, 0, 0], [0, 0, 0]]
        self.motion.feed(0, [row(100, 0), marker, row(100, 0), row(100.5, 8)])
        self.motion.flush(103)
        self.assertEqual(self.ledger.recent()[0]['net_mm'], 7.5)
        self.assertFalse(self.motion.reason)

    def test_missing_replay_is_reviewed(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 103)
        self.motion.feed(0, [row(100, 0)])
        self.motion.interrupted()
        self.motion.feed(0, [row(102, 5)])
        self.update('complete', 105, 103)
        self.motion.activity -= 3
        self.update('complete', 106, 103)
        self.assertIn('replay', self.ledger.recent()[0]['reason'])

    def test_disconnect_and_clock_reset_mark_review(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 102)
        self.motion.feed(0, [row(100, 0)])
        self.motion.flush(102)
        self.motion.disconnect('connection lost')
        self.assertEqual(self.ledger.recent()[0]['status'], 'review')
        self.update('standby', 90, 90)
        self.update('printing', 91, 93)
        self.update('standby', 1, 1)
        self.assertIn('restarted', self.ledger.recent()[0]['reason'])

    def test_unmapped_motion_prevents_settlement(self):
        self.update('standby', 99, 99)
        self.update('printing', 100, 102)
        self.motion.feed(1, [row(101, 0)])
        self.update('complete', 103, 102)
        self.motion.activity -= 3
        self.update('complete', 105, 102)
        self.assertIn('E1', self.ledger.recent()[0]['reason'])

    def test_observation_never_reclassified_as_pending(self):
        self.ledger.observe = True
        sid = self.ledger.start('test', {0: {'spool': 59}}, {0: 204})
        self.ledger.add(sid, 0, 10)
        self.ledger.finish(sid)
        self.assertEqual(self.ledger.pending(), [])
        self.assertEqual(self.ledger.recent()[0]['status'], 'observed')


class BridgeTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.status = print_status()
        self.inventory = spool()
        self.writes = []
        self.native = False
        self.objects = []
        self.multi = {}
        self.fail_readback = False
        self.readback_overrides = []
        self.gcode_ack = 'ok'
        self.fail_additive = False
        self.duplicate = False
        self.send_fragment_on_connect = True
        printer = web.Application()
        printer.router.add_route('*', '/{tail:.*}', self.upstream)
        self.server = TestServer(printer)
        await self.server.start_server()
        self.addAsyncCleanup(self.server.close)
        self.client = ClientSession(timeout=ClientTimeout(total=2))
        self.addAsyncCleanup(self.client.close)
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        base = str(self.server.make_url('/')).rstrip('/')
        self.env = patch.dict(os.environ, {'U1_URL': base, 'SPOOLMAN_URL': base,
                                          'FHS_SPOOLMAN_URL': base, 'FHS_SETTLEMENT': 'enabled',
                                          'FHS_DB': self.temp.name + '/test.sqlite'})
        self.env.start()
        self.addCleanup(self.env.stop)
        self.bridge = Bridge(self.client)
        self.addCleanup(self.bridge.ledger.db.close)
        self.bridge.stream_ok = self.bridge.monitoring = True
        self.body = {'channel': 0, 'spool_id': 59, 'uid': UID, 'previous_spool_id': 0, 'inventory': base}

    async def upstream(self, req):
        path = req.path
        if path == '/server/info':
            if getattr(self, 'offline', False):
                raise web.HTTPServiceUnavailable()
            return web.json_response({'result': {'components': ['spoolman'] if self.native else [],
                                                'failed_components': [], 'moonraker_version': getattr(self, 'version', '2.2.0')}})
        if path == '/server/config':
            return web.json_response({'result': {'config': {}}})
        if path == '/printer/objects/list':
            return web.json_response({'result': {'objects': ['filament_detect', 'print_task_config'] + self.objects}})
        if path == '/printer/objects/query':
            status = self.status
            if self.readback_overrides and self.writes and self.writes[-1][0] == 'script':
                status = self.readback_overrides.pop(0)
            return web.json_response({'result': {'status': status}})
        for sid, record in self.multi.items():
            if path == f'/api/v1/spool/{sid}' and req.method == 'GET':
                return web.json_response(record)
            if path == f'/api/v1/spool/{sid}/use' and req.method == 'PUT':
                self.writes.append((sid, (await req.json())['use_length']))
                record['remaining_weight'] -= 1
                return web.json_response(record)
        if path == '/api/v1/info':
            return web.json_response({'version': 'mock'})
        if path == '/api/v1/spool':
            entries = [self.inventory]
            if self.duplicate:
                entries.append(dict(self.inventory, id=60))
            return web.json_response(entries)
        if path == f"/api/v1/spool/{self.inventory['id']}" and req.method == 'GET':
            return web.json_response(self.inventory)
        if path == '/printer/gcode/script':
            body = await req.json()
            self.writes.append(('script', body))
            if self.status['print_task_config']['filament_official'][0]:
                return web.json_response({'error': {'message': 'Official filament is protected'}}, status=400)
            if not self.fail_readback:
                task = self.status['print_task_config']
                for field, value in zip(('filament_vendor', 'filament_type', 'filament_sub_type',
                                         'filament_color_rgba'), ('Jayo', 'PETG', 'Basic', '004FA6FF')):
                    channel = int(body['script'].split('CONFIG_EXTRUDER=')[1][0])
                    task[field][channel] = value
            return web.json_response({'result': self.gcode_ack})
        if path == '/api/v1/spool/59/use':
            self.writes.append(('use', await req.json()))
            self.inventory['remaining_weight'] -= 1
            if self.fail_additive:
                req.transport.close()
                return web.Response()
            return web.json_response(self.inventory)
        if path == '/api/v1/spool/59' and req.method == 'PATCH':
            body = await req.json()
            self.writes.append(('weight', body))
            self.inventory['remaining_weight'] = body['remaining_weight']
            return web.json_response(self.inventory)
        if path == '/klippysocket':
            ws = web.WebSocketResponse()
            await ws.prepare(req)
            self.printer_ws = ws
            for e in range(4):
                message = await ws.receive_json()
                self.assertEqual(message['id'], 210 + e)
                await ws.send_json({'id': 210 + e, 'result': {'header': EXPECTED_HEADER}})
            if self.send_fragment_on_connect:
                frame = json.dumps({'method': 'trapq_e0', 'params': {'data': [row(100, 0)]}}).encode()
                for opcode, payload in [(0x01, frame[:20]), (0x80, frame[20:])]:
                    self.assertLess(len(payload), 126)
                    req.transport.write(struct.pack('BB', opcode, len(payload)) + payload)
            async for _ in ws:
                pass
            return ws
        raise web.HTTPNotFound()

    async def assign(self):
        token = await self.bridge.prepare(self.body, 'fhs')
        return await self.bridge.assign(token, 'fhs')

    async def test_auto_environment_switch_and_restart(self):
        os.environ.pop('FHS_SETTLEMENT')
        b = Bridge(self.client)
        self.addCleanup(b.ledger.db.close)
        b.inventory_checked = b.last_settle = -100.
        b.stream_ok = True
        await b.poll()
        self.assertTrue(b.snapshot()['accounting_active'])
        await self.assign()
        self.pending()
        self.native = True
        with self.assertRaises(Refused):
            await b.verify_stock()
        self.assertEqual(b.snapshot()['environment'], 'native')
        self.assertFalse(b.snapshot()['accounting_active'])
        await b.settle()
        with self.assertRaises(Refused):
            await b.correct(dict(self.body, remaining_weight=100))
        self.native = False
        self.version = 'unknown'
        with self.assertRaises(Refused):
            await b.poll()
        self.assertEqual(b.snapshot()['environment'], 'unknown')
        self.offline = True
        with self.assertRaises(ClientError):
            await b.poll()
        self.assertEqual(b.snapshot()['environment'], 'waiting')
        self.assertEqual(len(self.writes), 1)
        self.offline, self.version = False, 'v2.2.0'
        await b.poll()
        self.assertEqual(b.ledger.assignments()[0]['spool'], 59)
        await b.settle()
        restarted = Bridge(self.client)
        self.addCleanup(restarted.ledger.db.close)
        restarted.stream_ok = True
        restarted.inventory_checked = restarted.last_settle = -100.
        await restarted.poll()
        self.assertEqual([x for k,x in self.writes if k == 'use'], [{'use_length': 20.25}])
        self.assertTrue(restarted.snapshot()['accounting_active'])

    async def test_native_suspends_stream_and_active_print(self):
        self.send_fragment_on_connect = False
        b = self.bridge
        b.stream_ok = False
        await self.assign()
        task = create_task(b.monitor())
        async def until(predicate):
            while not predicate():
                await sleep(.05)
        try:
            await wait_for(until(lambda: b.stream_ok), 3)
            self.status['print_stats']['state'] = 'printing'
            await wait_for(until(lambda: b.motion.session is not None), 3)
            self.objects = ['AFC_lane E0']
            b.last_stock = -100.
            await wait_for(until(lambda: b.environment == 'native' and not b.stream_ok), 3)
            self.assertIsNone(b.motion.session)
            self.assertEqual(b.ledger.recent()[0]['phase'], 'review')
            self.status['print_stats']['state'] = 'standby'
            self.objects.clear()
            await wait_for(until(lambda: b.snapshot()['accounting_active']), 6)
            self.assertEqual(b.ledger.assignments()[0]['spool'], 59)
            self.assertEqual(len(self.writes), 1)
        finally:
            task.cancel()
            await gather(task, return_exceptions=True)

    async def test_manual_e3_without_uid_or_weight_write(self):
        self.inventory.pop('extra')
        original = deepcopy(self.inventory)
        body = dict(self.body, manual=True, channel=3)
        with self.assertRaises(Refused):
            await self.bridge.prepare(body, 'fhs')
        del body['uid']
        with self.assertRaises(Refused):
            await self.bridge.prepare(dict(body, manual=False), 'fhs')
        token = await self.bridge.prepare(body, 'fhs')
        self.assertFalse(self.writes)
        self.assertTrue((await self.bridge.assign(token, 'fhs'))['ok'])
        with self.assertRaises(Refused):
            await self.bridge.assign(token, 'fhs')
        self.assertEqual(self.inventory, original)
        self.assertEqual(len(self.writes), 1)
        self.assertIn('CONFIG_EXTRUDER=3', self.writes[0][1]['script'])
        b = Bridge(self.client)
        self.addCleanup(b.ledger.db.close)
        b.inventory_checked = b.last_settle = -100.
        b.stream_ok = True
        await b.poll()
        self.status['print_stats']['state'] = 'printing'
        self.status['toolhead'].update(estimated_print_time=101, print_time=103)
        await b.poll()
        baseline = b.ledger.db.execute("SELECT baseline FROM usage WHERE channel=3").fetchone()
        self.assertEqual(baseline[0], 204)
        self.assertEqual(b.ledger.assignments()[3]['spool'], 59)

    async def test_manual_rechecks_firmware_and_metadata(self):
        self.body.pop('uid')
        self.body['manual'] = True
        token = await self.bridge.prepare(self.body, 'fhs')
        self.native = True
        with self.assertRaises(Refused):
            await self.bridge.assign(token, 'fhs')
        self.native = False
        token = await self.bridge.prepare(self.body, 'fhs')
        self.inventory['filament']['color_hex'] = '123456'
        with self.assertRaises(Refused):
            await self.bridge.assign(token, 'fhs')
        self.inventory['archived'] = True
        with self.assertRaises(Refused):
            await self.assign()
        self.assertFalse(self.writes)

    async def test_assign_verifies_and_persists(self):
        result = await self.assign()
        self.assertTrue(result['ok'])
        self.assertEqual(self.bridge.ledger.assignments()[0]['spool'], 59)
        text = self.writes[0][1]['script']
        self.assertIn('CONFIG_EXTRUDER=0 VENDOR=Jayo', text)
        self.assertNotIn('FORCE', text)

    async def test_changed_uid_protected_and_native_are_blocked(self):
        for why in ('duplicate', 'native'):
            self.duplicate = why == 'duplicate'
            self.native = why == 'native'
            with self.assertRaises(Refused):
                await self.assign()
        self.assertEqual(self.writes, [])
        self.native = False
        self.status['print_task_config']['filament_official'][0] = True
        with self.assertRaisesRegex(Refused, 'Official filament is protected'):
            await self.assign()
        self.assertEqual(len(self.writes), 1)
        self.assertEqual(self.bridge.ledger.assignments(), {})

    async def test_expired_proof_and_partial_assign(self):
        token = await self.bridge.prepare(self.body, 'fhs')
        with self.assertRaises(Refused):
            await self.bridge.assign(token, 'other')
        self.fail_readback = True
        with patch('bridge.ASSIGN_READBACK_SECONDS', .1):
            with self.assertRaisesRegex(Refused, 'readback timed out.*metadata differs'):
                await self.assign()
        self.assertEqual(self.bridge.ledger.assignments(), {})
        self.assertEqual(self.bridge.ledger.intents()[0]['spool'], 59)

    async def test_cancelled_printer_and_delayed_readback_send_gcode_once(self):
        for lag in ('metadata', 'motion'):
            with self.subTest(lag=lag):
                self.status = print_status('cancelled')
                self.writes.clear()
                first = deepcopy(self.status)
                if lag == 'motion':
                    first['toolhead']['print_time'] = 106
                    self.set_filament(first)
                self.readback_overrides = [first]
                self.bridge.ledger.db.execute("DELETE FROM assignment")
                self.assertTrue((await self.assign())['ok'])
                self.assertEqual(len(self.writes), 1)
                self.assertEqual(self.bridge.ledger.intents(), [])

    @staticmethod
    def set_filament(status, values=('Jayo', 'PETG', 'Basic', '004FA6FF')):
        task = status['print_task_config']
        for field, value in zip(('filament_vendor', 'filament_type', 'filament_sub_type',
                                 'filament_color_rgba'), values):
            task[field][0] = value

    async def test_unexpected_ack_requires_verified_readback(self):
        self.gcode_ack = None
        self.assertTrue((await self.assign())['ok'])
        self.assertEqual(len(self.writes), 1)

    async def test_print_and_pause_do_not_block_native_assign(self):
        for state in ('printing', 'paused'):
            self.status = print_status(state)
            self.writes.clear()
            self.bridge.ledger.intent(0, 60, UID, ('Old', 'PLA', 'Basic', 'FFFFFF'))
            self.bridge.ledger.intent(1, 61, UID, ('Other', 'PLA', 'Basic', 'FFFFFF'))
            self.assertTrue((await self.assign())['ok'])
            self.assertEqual(len(self.writes), 1)
            self.assertEqual(self.bridge.ledger.assignments()[0]['spool'], 59)
            self.assertEqual([x['channel'] for x in self.bridge.ledger.intents()], [1])

    async def test_new_prepare_supersedes_only_same_channel(self):
        old = await self.bridge.prepare(self.body, 'fhs')
        new = await self.bridge.prepare(self.body, 'fhs')
        with self.assertRaisesRegex(Refused, 'authorization expired'):
            await self.bridge.assign(old, 'fhs')
        self.assertTrue((await self.bridge.assign(new, 'fhs'))['ok'])
        self.assertEqual(len(self.writes), 1)

    async def test_retry_matching_intent_commits_without_native_replay(self):
        self.set_filament(self.status)
        self.bridge.ledger.intent(0, 59, UID, ('Jayo', 'PETG', 'Basic', '004FA6FF'))
        self.assertTrue((await self.assign())['ok'])
        self.assertEqual(self.bridge.ledger.intents(), [])
        self.assertEqual(self.writes, [])

    async def test_unload_requires_two_observations_and_preserves_history(self):
        self.status['print_task_config']['filament_exist'] = [True, False, False, False]
        self.assertTrue((await self.assign())['ok'])
        self.pending()
        self.status['print_task_config']['filament_exist'][0] = False
        self.bridge.sync_assignments(self.status)
        self.assertIn(0, self.bridge.ledger.assignments())
        self.bridge.sync_assignments(self.status)
        self.assertNotIn(0, self.bridge.ledger.assignments())
        self.assertEqual(self.bridge.ledger.recent()[0]['spool'], 59)

    async def test_beta1_intent_survives_restart_and_manual_reconcile(self):
        values = ('Sunlu', 'PLA', 'Basic', '2D96E1FF')
        uid = '0474ECA47E2681'
        self.inventory.update(id=3, extra={'card_uids': json.dumps(uid)})
        self.bridge.ledger.intent(0, 3, uid, values)
        self.bridge.ledger.db.close()
        self.bridge = Bridge(self.client)
        self.addCleanup(self.bridge.ledger.db.close)
        self.bridge.stream_ok = self.bridge.monitoring = self.bridge.inventory_ok = True
        await self.bridge.verify_stock()
        self.status = print_status('standby', 306.30386008333335, 11.091289970833332)
        self.set_filament(self.status, values)
        self.bridge.status = self.status
        self.bridge.last_status = time.monotonic()
        current = self.bridge.snapshot()
        self.assertTrue(current['idle'])
        self.assertTrue(current['printer_idle'])
        self.assertTrue(current['assign_ready'])
        self.assertTrue(current['assignment_pending'])
        self.assertFalse(self.bridge.snapshot(legacy=True)['idle'])
        with self.assertRaisesRegex(Refused, 'No matching'):
            await self.bridge.reconcile({'action': 'accept', 'channel': 0, 'spool_id': 4})
        self.assertIn('token', await self.bridge.prepare(dict(self.body, spool_id=3, uid=uid), 'fhs'))
        self.assertEqual(await self.bridge.reconcile({'action': 'accept', 'channel': 0, 'spool_id': 3}),
                         {'ok': True, 'channel': 0, 'spool_id': 3})
        self.assertEqual(self.writes, [])
        self.assertEqual(self.bridge.ledger.assignments()[0]['uid'], uid)
        self.assertEqual(self.bridge.ledger.intents(), [])
        self.assertTrue(self.bridge.snapshot()['assign_ready'])

    async def test_reconcile_requires_fresh_idle_and_matching_uid(self):
        expected = ('Jayo', 'PETG', 'Basic', '004FA6FF')
        self.set_filament(self.status, expected)
        self.bridge.ledger.intent(0, 59, UID, expected)
        body = {'action': 'accept', 'channel': 0, 'spool_id': 59}
        self.duplicate = True
        with self.assertRaisesRegex(Refused, 'not uniquely linked'):
            await self.bridge.reconcile(body)
        self.duplicate = False
        self.status['print_task_config']['filament_color_rgba'][0] = 'FFFFFFFF'
        with self.assertRaisesRegex(Refused, 'Metadata does not match'):
            await self.bridge.reconcile(body)
        self.set_filament(self.status, expected)
        unique_binding = self.bridge.unique_binding

        async def print_started(*args):
            record = await unique_binding(*args)
            self.status['print_stats']['state'] = 'printing'
            return record

        with patch.object(self.bridge, 'unique_binding', new=print_started):
            with self.assertRaisesRegex(Refused, 'Printer is busy'):
                await self.bridge.reconcile(body)
        self.assertEqual(self.writes, [])
        self.assertEqual(self.bridge.ledger.assignments(), {})
        self.assertEqual(len(self.bridge.ledger.intents()), 1)

    def pending(self):
        sid = self.bridge.ledger.start('test', {0: {'spool': 59}}, {0: 204})
        self.bridge.ledger.add(sid, 0, 20.25)
        self.bridge.ledger.finish(sid)
        self.bridge.status = self.status

    async def test_completed_four_color_print_roundoff_then_enable(self):
        b = self.bridge
        b.status = self.status
        ids = (57, 46, 1, 33)
        mapping = {e: {'spool': sid} for e, sid in enumerate(ids)}
        baseline = {e: 204 for e in mapping}
        for sid in ids:
            self.multi[sid] = dict(spool(), id=sid)
        m = b.motion
        for observe in (True, False):
            b.diagnostic = b.ledger.observe = observe
            start = 100 if observe else 200
            m.update('standby', '', start-1, start-1, True, mapping, baseline)
            m.update('printing', 'four', start, start+3, False, mapping, baseline)
            for e in mapping:
                m.feed(e, [row(start, 0, e+2), [start+1, -2.7526653149776866e-18,
                           2, -180, [e+2], [1]], row(start+1, e+2, -1)])
            m.update('complete', 'four', start+4, start+3, True, mapping, baseline)
            m.activity -= 3
            m.update('complete', 'four', start+5, start+3, True, mapping, baseline)
            await b.settle()
            await b.settle()
            latest = b.ledger.recent()[:4]
            self.assertEqual({r['phase'] for r in latest}, {'closed'})
            self.assertEqual({r['status'] for r in latest}, {'observed' if observe else 'billed'})
            self.assertEqual(self.writes, [] if observe else [(57, 1), (46, 2), (1, 3), (33, 4)])

    async def test_active_weight_correction_excludes_same_spool(self):
        b = self.bridge
        b.status = self.status
        sid = b.ledger.start('manual', {0: {'spool': 59}}, {0: 204})
        b.ledger.add(sid, 0, 7)
        await b.correct(dict(self.body, remaining_weight=199))
        b.ledger.add(sid, 0, 8)
        b.ledger.finish(sid)
        await b.settle()
        self.assertEqual(self.writes, [('weight', {'remaining_weight': 199})])
        self.assertEqual(b.ledger.recent()[0]['status'], 'review')

    async def test_beta5_four_heads_cancel_swap_restart_once(self):
        b = self.bridge
        b.inventory_checked = b.last_settle = -100.
        ids = (57, 46, 1, 33)
        durations = (-2.7526653149776866e-18, -2.955442991207578e-19,
                     -1.7717392664134233e-18, -1.27134137123839e-18)
        for e, sid in enumerate(ids):
            uid = f'{sid:014X}'
            self.multi[sid] = dict(spool(), id=sid, extra={'card_uids': uid})
            fields = spindle_metadata(self.multi[sid], 'Basic')
            b.ledger.intent(e, sid, uid, fields)
            b.ledger.assigned(e, True)
            for name, value in zip(('filament_vendor', 'filament_type',
                                    'filament_sub_type', 'filament_color_rgba'), fields):
                self.status['print_task_config'][name][e] = value
        await b.poll()
        self.status['print_stats']['state'] = 'printing'
        self.status['toolhead'].update(estimated_print_time=101, print_time=103)
        await b.poll()
        for e, dt in enumerate(durations):
            b.motion.feed(e, [row(101, 0, 10+e), [102, dt, 2, 5, [10+e], [1]],
                              row(101, 0, 10+e), row(102, 10+e, -1)])
        self.status['print_stats']['state'] = 'paused'
        self.status['toolhead'].update(estimated_print_time=104, print_time=103)
        await b.poll()
        b.motion.feed(0, [row(104, 9, 20)])
        self.multi[65] = dict(spool(), id=65)
        b.motion.reassign(0, 65, 204, 105)
        self.status['print_stats']['state'] = 'printing'
        self.status['toolhead'].update(estimated_print_time=106, print_time=108)
        await b.poll()
        b.motion.feed(0, [row(107, 29, 6)])
        self.status['print_stats']['state'] = 'cancelled'
        self.status['toolhead'].update(estimated_print_time=109)
        await b.poll()
        b.motion.activity -= 3
        await b.poll()
        await b.settle()
        expected = [(57, 9), (65, 6), (46, 10), (1, 11), (33, 12)]
        self.assertEqual(self.writes, expected)
        self.assertTrue(all(r['status'] == 'billed' for r in b.ledger.recent()))
        b.ledger.db.close()
        restarted = Bridge(self.client)
        self.addCleanup(restarted.ledger.db.close)
        restarted.stream_ok = restarted.monitoring = True
        restarted.status = self.status
        await restarted.settle()
        self.assertEqual(self.writes, expected)
        self.assertEqual([restarted.ledger.assignments()[e]['spool'] for e in range(4)], list(ids))

    async def test_beta4_observe_review_does_not_block_or_bill_history(self):
        ledger = self.bridge.ledger
        ledger.observe = True
        for reason in ('', 'E0: negative duration'):
            old = ledger.start('observe', {0: {'spool': 59}}, {0: 204})
            ledger.add(old, 0, 999)
            ledger.finish(old, reason)
        ledger.db.close()
        self.bridge.ledger = Bridge(self.client).ledger
        self.addCleanup(self.bridge.ledger.db.close)
        self.pending()
        await self.bridge.settle()
        self.assertEqual(self.writes, [('use', {'use_length': 20.25})])
        self.assertEqual([r['status'] for r in self.bridge.ledger.recent() if r['spool']==59],
                         ['billed', 'review', 'observed'])

    async def test_slow_status_poll_with_and_without_missed_pause(self):
        b = self.bridge
        b.inventory_checked = b.last_settle = -100.
        await b.poll()
        stats = self.status['print_stats']
        stats.update(state='printing', total_duration=1, print_duration=1)
        await b.poll()
        for printed in (5, 7):
            b.last_status -= 4
            stats.update(total_duration=stats['total_duration']+4, print_duration=printed)
            await b.poll()
            self.assertEqual(bool(b.motion.reason), printed == 7)

    async def test_native_printer_objects_prevent_usage(self):
        self.pending()
        for native in ('Spoolman', 'spoollink', 'AFC_lane E0'):
            self.objects = [native]
            await self.bridge.settle()
            self.assertEqual(self.writes, [])
        self.assertEqual(len(self.bridge.ledger.pending()), 1)

    async def test_additive_response_loss_is_never_replayed(self):
        self.pending()
        self.fail_additive = True
        await self.bridge.settle()
        await self.bridge.settle()
        self.assertEqual(self.writes, [('use', {'use_length': 20.25})])
        self.assertEqual(self.bridge.ledger.recent()[0]['status'], 'review')
        self.pending()
        await self.bridge.settle()
        self.assertEqual(len(self.writes), 1)

    async def test_weight_correction_covers_prior_pending(self):
        self.pending()
        await self.bridge.correct(dict(self.body, remaining_weight=199))
        await self.bridge.settle()
        self.assertEqual(self.writes, [('weight', {'remaining_weight': 199})])
        self.assertEqual(self.bridge.ledger.recent()[0]['status'], 'covered_by_weight')

    async def test_unresolved_portion_blocks_same_spool_in_same_session(self):
        ledger = self.bridge.ledger
        sid = ledger.start('reloaded', {0: {'spool': 59}, 1: {'spool': 59}}, {0: 204, 1: 204})
        ledger.add(sid, 0, 20)
        ledger.add(sid, 1, 15)
        ledger.finish(sid)
        ledger.state(ledger.pending()[0], 'review')
        self.bridge.status = self.status
        await self.bridge.settle()
        self.assertEqual(self.writes, [])
        self.assertEqual([row['status'] for row in ledger.recent() if row['spool'] == 59],
                         ['review', 'review'])

    async def test_external_weight_change_and_native_exclusion(self):
        self.pending()
        self.native = True
        await self.bridge.settle()
        self.assertEqual(self.writes, [])
        self.native = False
        self.inventory['remaining_weight'] = 199
        await self.bridge.settle()
        self.assertEqual(self.bridge.ledger.recent()[0]['status'], 'review')
        self.assertEqual(self.writes, [])

    async def test_main_service_endpoints_and_client_allowlist(self):
        for allowed in ('127.0.0.1', '192.0.2.1'):
            with patch.dict(os.environ, {'FHS_CLIENT_IPS': allowed,
                                         'FHS_DB': self.temp.name + '/app.sqlite'}):
                server = TestServer(create_app())
                await server.start_server()
                try:
                    async def status_ready():
                        while True:
                            async with self.client.get(server.make_url('/v1/status')) as response:
                                if allowed != '127.0.0.1':
                                    self.assertEqual(response.status, 403)
                                    return
                                payload = await response.json()
                                if payload['online']:
                                    self.assertEqual(len(payload['channels']), 4)
                                    return
                            await sleep(.1)
                    await wait_for(status_ready(), 3)
                    async with self.client.get(server.make_url('/v1/diagnostics')) as response:
                        self.assertEqual(response.status, 200 if allowed == '127.0.0.1' else 403)
                finally:
                    await server.close()

    async def test_real_service_assign_print_and_settle(self):
        self.send_fragment_on_connect = False
        with patch.dict(os.environ, {'FHS_CLIENT_IPS': '127.0.0.1',
                                     'FHS_DB': self.temp.name + '/end-to-end.sqlite'}):
            server = TestServer(create_app())
            await server.start_server()
            try:
                async def wait_status(predicate, timeout=4):
                    async def observe():
                        while True:
                            async with self.client.get(server.make_url('/v1/diagnostics')) as res:
                                if predicate(await res.json()):
                                    return
                            await sleep(.1)
                    await wait_for(observe(), timeout)

                await wait_status(lambda data: data['status'].get('idle') and
                                  data['status'].get('inventory'))
                async with self.client.post(server.make_url('/v1/assign/prepare'),
                                            json=self.body) as res:
                    self.assertEqual(res.status, 200)
                    token = await res.json()
                async with self.client.post(server.make_url('/v1/assign'), json=token) as res:
                    self.assertTrue((await res.json())['ok'])
                self.status['print_stats']['state'] = 'printing'
                self.status['toolhead'].update(estimated_print_time=101, print_time=103)
                await wait_status(lambda d: any(r['phase'] == 'tracking' for r in d['ledger']))
                await self.printer_ws.send_json({'method': 'trapq_e0',
                                               'params': {'data': [row(101, 5)]}})
                old_ws = self.printer_ws
                await old_ws.close()
                await wait_status(lambda d: self.printer_ws is not old_ws and
                                  d['status'].get('motion_online'))
                await self.printer_ws.send_json({'method': 'trapq_e0',
                                               'params': {'data': [row(101, 5)]}})
                self.status['print_stats']['state'] = 'complete'
                self.status['toolhead']['estimated_print_time'] = 106
                await wait_status(lambda d: any(r['status'] == 'billed' for r in d['ledger']), 8)
                self.assertEqual([body for kind, body in self.writes if kind == 'use'],
                                 [{'use_length': 5}])
            finally:
                await server.close()

    async def test_four_subscriptions_and_fragmented_message(self):
        task = create_task(self.bridge.stream())
        try:
            async def seen():
                while not self.bridge.motion.last[0]:
                    await sleep(.01)
            await wait_for(seen(), 2)
            self.assertTrue(self.bridge.stream_ok)
            self.assertEqual(self.bridge.motion.last[0][3], 5)
        finally:
            task.cancel()
            await gather(task, return_exceptions=True)


class ProtocolTest(unittest.TestCase):
    def test_migration_preserves_beta2_mapping_and_usage_rows(self):
        with tempfile.TemporaryDirectory() as directory:
            filename = directory + '/beta2.sqlite'
            old = sqlite3.connect(filename)
            old.executescript("""
                CREATE TABLE assignment(channel INTEGER PRIMARY KEY, spool INTEGER UNIQUE,
                    uid TEXT, metadata TEXT);
                INSERT INTO assignment VALUES (0,59,'04F594A47E2681','[]');
                CREATE TABLE usage(session INTEGER, channel INTEGER, spool INTEGER, baseline REAL,
                    net_mm REAL, billed_mm REAL, status TEXT, PRIMARY KEY(session,channel));
                INSERT INTO usage VALUES (7,0,59,200,12,12,'billed');
            """)
            old.close()
            migrated = Ledger(filename, 'one')
            try:
                self.assertEqual(migrated.assignments()[0]['spool'], 59)
                self.assertEqual(migrated.assignments()[0]['loaded'], 1)
                row = migrated.db.execute('SELECT part,net_mm,billed_mm,status FROM usage').fetchone()
                self.assertEqual(tuple(row), (0, 12, 12, 'billed'))
            finally:
                migrated.db.close()

    def test_sending_row_recovers_as_review_after_restart(self):
        with tempfile.TemporaryDirectory() as directory:
            filename = directory + '/recovery.sqlite'
            first = Ledger(filename, 'one')
            sid = first.start('test', {0: {'spool': 59}}, {0: 204})
            first.add(sid, 0, 40)
            first.finish(sid)
            self.assertTrue(first.claim(first.pending()[0]))
            first.db.close()
            restarted = Ledger(filename, 'one')
            try:
                self.assertEqual(restarted.pending(), [])
                self.assertEqual(restarted.recent()[0]['status'], 'review')
            finally:
                restarted.db.close()

    def test_uid_formats_and_injection_refusal(self):
        fixture = spool()
        fixture['extra']['card_uids'] = '00:11:22:33,' + UID
        self.assertEqual(binding_uids(fixture), {'00112233', UID})
        fixture['filament']['vendor']['name'] = 'test\nG28'
        with self.assertRaises(Refused):
            spindle_metadata(fixture, 'Basic')


if __name__ == '__main__':
    unittest.main()
