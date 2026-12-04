import sys
import unittest
from dataclasses import replace
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from u1_assignment_sim import Assignment, Candidate, Result, Simulator, Spool, Status


class U1AssignmentTests(unittest.TestCase):
    candidate = Candidate(15, "04A1B2C3D4E5F6")
    record = Spool(15, '"04AABBCCDDEE00, 04A1B2C3D4E5F6"')

    def test_remapped_channel_and_delayed_confirmation(self):
        sim = Simulator(spools=[self.record])
        before = sim.spools
        result = Assignment(sim).start(1, self.candidate, sim.status, confirmed=True)
        self.assertEqual(result, Result.CONFIRMED)
        self.assertEqual(sim.commands, ["SET_SPOOL_ID CHANNEL=1 SPOOL_ID=15"])
        self.assertEqual(sim.status.spool_ids, (7, 15, 5, 6))
        self.assertEqual(sim.status.mapping, (1, 0, 3, 2))
        self.assertEqual(sim.spools, before)

    def test_preflight_refusals(self):
        cases = {
            "printing": dict(printer_state="printing"),
            "paused": dict(paused=True),
            "active sd": dict(sd_active=True),
            "busy idle timeout": dict(idle="Printing"),
            "unready": dict(klippy="startup"),
            "unknown state": dict(printer_state="?"),
            "duplicate map": dict(mapping=(0, 0, 2, 3)),
            "missing map": dict(mapping=(1, 0, 3, -1)),
            "inconsistent AFC": dict(afc_ids=(7, 2, 9, 6)),
            "missing UID": dict(reader_uids=(None, 0, 0, 0)),
            "text zero UID": dict(reader_uids=("0", 0, 0, 0)),
            "zero bytes UID": dict(reader_uids=((0, 0), 0, 0, 0)),
            "old UID": dict(reader_uids=((0x04, 0xA1), 0, 0, 0)),
        }
        for name, fields in cases.items():
            with self.subTest(name=name):
                sim = Simulator(status=replace(Status(), **fields), spools=[self.record])
                self.assertEqual(Assignment(sim).start(0, self.candidate, sim.status, confirmed=True),
                                 Result.REFUSED)
                self.assertEqual(sim.commands, [])

    def test_incomplete_nonmatching_and_duplicate_card_uids(self):
        for records in [[], [Spool(15, '"0004A1B2C3D4E5F6"')],
                        [replace(self.record, archived=True)],
                        [self.record, replace(self.record, spool_id=21)]]:
            sim = Simulator(spools=records)
            self.assertEqual(Assignment(sim).start(1, self.candidate, sim.status, confirmed=True), Result.REFUSED)
            self.assertEqual(sim.commands, [])
        sim = Simulator(spools=[self.record])
        sim.inventory_complete = False
        self.assertEqual(Assignment(sim).start(1, self.candidate, sim.status, confirmed=True), Result.REFUSED)
        sim.inventory_complete = True
        sim.spoolman_identity_matches = False
        self.assertEqual(Assignment(sim).start(1, self.candidate, sim.status, confirmed=True), Result.REFUSED)

    def test_candidate_must_still_be_present_and_confirmed(self):
        for candidate, confirmed in [(replace(self.candidate, present=False), True),
                                     (replace(self.candidate, generation=2), True),
                                     (replace(self.candidate, config_generation=2), True),
                                     (replace(self.candidate, observed_at=-3), True),
                                     (replace(self.candidate, source="fallback"), True),
                                     (replace(self.candidate, spool_id=0), True),
                                     (self.candidate, False)]:
            sim = Simulator(spools=[self.record])
            self.assertEqual(Assignment(sim).start(1, candidate, sim.status, confirmed=confirmed), Result.REFUSED)
            self.assertEqual(sim.commands, [])

    def test_changed_mapping_after_selection_is_refused(self):
        sim = Simulator(spools=[self.record])
        shown = replace(sim.status, mapping=(0, 1, 2, 3))
        self.assertEqual(Assignment(sim).start(1, self.candidate, shown, confirmed=True), Result.REFUSED)
        self.assertEqual(sim.commands, [])

    def test_existing_assignment_does_not_submit(self):
        sim = Simulator(spools=[self.record],
                        status=replace(Status(), spool_ids=(15, 2, 5, 6), afc_ids=(15, 2, 5, 6)))
        self.assertEqual(Assignment(sim).start(0, self.candidate, sim.status, confirmed=True),
                         Result.ALREADY_ASSIGNED)
        self.assertEqual(sim.commands, [])

    def test_lost_ack_then_reconnect_verifies_without_retry(self):
        sim = Simulator(spools=[self.record])
        sim.drop_ack = True
        assignment = Assignment(sim)
        self.assertEqual(assignment.start(0, self.candidate, sim.status, confirmed=True), Result.UNKNOWN)
        self.assertEqual(assignment.start(0, self.candidate, sim.status, confirmed=True), Result.REFUSED)
        sim.connected = True
        self.assertEqual(assignment.verify(), Result.CONFIRMED)
        self.assertEqual(len(sim.commands), 1)

    def test_changed_mapping_or_reader_uid_at_apply(self):
        for fields in (dict(mapping=(0, 1, 2, 3)), dict(reader_uids=((0, 0), 0, 0, 0)),
                       dict(spool_ids=(7, 8, 5, 6), afc_ids=(7, 8, 5, 6))):
            with self.subTest(fields=fields):
                sim = Simulator(spools=[self.record])
                sim.before_apply = lambda target: setattr(target, "status", replace(target.status, **fields))
                self.assertEqual(Assignment(sim).start(0, self.candidate, sim.status, confirmed=True),
                                 Result.CONFLICT)
                self.assertEqual(sim.status.spool_ids[0], 7)
                self.assertEqual(len(sim.commands), 1)

    def test_print_started_before_apply(self):
        sim = Simulator(spools=[self.record])
        sim.before_apply = lambda target: setattr(target, "status", replace(target.status, sd_active=True))
        self.assertEqual(Assignment(sim).start(0, self.candidate, sim.status, confirmed=True), Result.UNKNOWN)
        self.assertEqual(sim.status.spool_ids[0], 7)
        self.assertEqual(len(sim.commands), 1)

    def test_no_network_transport(self):
        with self.assertRaises(TypeError):
            Assignment("http://127.0.0.1:7125")


if __name__ == "__main__":
    unittest.main()
