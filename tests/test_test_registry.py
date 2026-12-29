import struct
import unittest

from tools.build_test_registry import ACCU_TEST_SUITE_TERMINAL, DESCRIPTOR_SIZE, registry_entries


def table(*ids, flags=0):
    rows = []
    for test_id in ids:
        descriptor = bytearray(DESCRIPTOR_SIZE)
        struct.pack_into(">H", descriptor, 0, test_id)
        struct.pack_into(">I", descriptor, 24, flags)
        rows.append(descriptor)
    return b"".join(rows) + bytes(DESCRIPTOR_SIZE)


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

    def test_orders_terminal_descriptors_after_ordinary_rows(self):
        fixtures = [("terminal", table(65535, 65280, flags=ACCU_TEST_SUITE_TERMINAL)),
                    ("ordinary", table(65279, 4061, 19))]
        self.assertEqual([test for test, _ in registry_entries(fixtures)], [19, 4061, 65279, 65280, 65535])

    def test_requires_terminal_flag_for_reserved_ids(self):
        for test_id in (65280, 65535):
            with self.subTest(test_id=test_id):
                with self.assertRaisesRegex(ValueError, f"{test_id} requires ACCU_TEST_SUITE_TERMINAL"):
                    registry_entries([("ordinary", table(test_id))])

    def test_rejects_terminal_flag_below_reserved_range(self):
        with self.assertRaisesRegex(ValueError, "65279 is below the suite-terminal range"):
            registry_entries([("terminal", table(65279, flags=ACCU_TEST_SUITE_TERMINAL))])

    def test_retired_clock_id_cannot_be_reused(self):
        with self.assertRaisesRegex(ValueError, "3999 is retired"):
            registry_entries([("ordinary", table(3999))])
