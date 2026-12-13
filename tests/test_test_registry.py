import struct
import unittest

from tools.build_test_registry import DESCRIPTOR_SIZE, registry_entries


def table(*ids):
    return b"".join(struct.pack(">H", test_id) + bytes(DESCRIPTOR_SIZE - 2) for test_id in (*ids, 0))


class TestRegistry(unittest.TestCase):
    def test_orders_interleaved_tables_and_keeps_offsets(self):
        tables = [("boot", table(100, 140, 101)), ("cpu", table(1, 15))]
        self.assertEqual(registry_entries(tables), [
            (1, ("cpu", 0)),
            (15, ("cpu", DESCRIPTOR_SIZE)),
            (100, ("boot", 0)),
            (101, ("boot", 2 * DESCRIPTOR_SIZE)),
            (140, ("boot", DESCRIPTOR_SIZE)),
        ])

    def test_rejects_duplicate_ids_across_tables(self):
        with self.assertRaisesRegex(ValueError, "duplicate test ID 15"):
            registry_entries([("cpu", table(1, 15)), ("fault", table(15))])

    def test_rejects_an_embedded_zero_descriptor(self):
        with self.assertRaisesRegex(ValueError, "zero test ID"):
            registry_entries([("cpu", table(1, 0, 15))])
