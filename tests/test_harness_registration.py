"""Common dispatch must get test policy from descriptors, never ID cases."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
COMMON = ["main.c", "fault.c", "probe_capture.c", "test_policy.c", "report.c", "test_overlay.c",
          "run_options.c", "text_export.c", "trace_stream.c", "optical_grid.c"]


def policy_cases(source):
    source = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"', '', source, flags=re.S)
    named = re.findall(r'\b[A-Z][A-Z_0-9]*(?:_ID|_FIRST|_LAST)\b', source)
    numeric = re.findall(r'\b(?:id|test_id)\s*(?:==|!=|>=|<=|>|<)\s*[1-9][0-9]{2,}\b', source)
    return named + numeric


class RegistrationTests(unittest.TestCase):
    def test_common_dispatch_has_no_test_id_policy_cases(self):
        for name in COMMON:
            with self.subTest(file=name):
                self.assertEqual(policy_cases((ROOT / "src" / name).read_text()), [])

    def test_guard_distinguishes_policy_from_generic_id_lookup(self):
        self.assertTrue(policy_cases('if (id == 586) quiet();'))
        self.assertTrue(policy_cases('if (id >= REUSE_FIRST) quiet();'))
        self.assertTrue(policy_cases('switch (id) { case EEPROM_IDENTITY_ID: return; }'))
        self.assertEqual(policy_cases('if (id <= UINT16_MAX && test->id == id) return test;'), [])
        self.assertEqual(policy_cases('/* id == 586 */ log("EEPROM_IDENTITY_ID");'), [])
