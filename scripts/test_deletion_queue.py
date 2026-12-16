"""Only a pending delete with a missing created target matches the reload failure."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "re"))
from deletion_queue import pending_deletes  # noqa: E402
from save_diff import Save  # noqa: E402


class Sample(Save):
    def __init__(self, vm, created=()):
        self.globals = {1001: vm}
        self.created = created
        self.formids = []


PREFIX = b"\x06\x00" + struct.pack("<II", 1, 8) + b"cwscript" + bytes(12)
DELETE = bytes.fromhex("05 00 00 00 00 80 08 3c")


class DeletionQueue(unittest.TestCase):
    def test_fourth_queue_checks_the_target_against_change_forms(self):
        vm = PREFIX + struct.pack("<I", 1) + DELETE
        self.assertEqual(pending_deletes(Sample(vm)), [(4, len(vm) - 8, 0, 0xFF00083C, True)])
        self.assertFalse(pending_deletes(Sample(vm, {0xFF00083C}))[0].missing)

    def test_null_target_is_accepted_alongside_a_missing_copy(self):
        vm = PREFIX + struct.pack("<I", 2) + DELETE[:5] + bytes(3) + DELETE
        self.assertEqual([d.missing for d in pending_deletes(Sample(vm))], [False, True])

    def test_empty_queues_ignore_a_matching_byte_sequence_elsewhere(self):
        self.assertEqual(pending_deletes(Sample(PREFIX + bytes(4) + DELETE)), [])

    def test_unknown_or_truncated_queues_are_inconclusive(self):
        for vm in (DELETE, PREFIX * 2, PREFIX + struct.pack("<I", 1) + bytes(8),
                   PREFIX + struct.pack("<I", 1) + DELETE[:-1]):
            with self.assertRaises(ValueError):
                pending_deletes(Sample(vm))
