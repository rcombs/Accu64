import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from check_rsp_branch_layout import check_layout


class RspBranchLayoutTests(unittest.TestCase):
    def setUp(self):
        self.symbols = {
            'branch_trial': (0x80080AD0, 0x240),
            'scalar_branch': (0x8008366C, 0x480),
            'write_program': (0x8001DF04, 0x34),
            'wait_beam_line': (0x8001E02C, 0x54),
            'accu_rsp_branch_warm_bytes': (1024, 0),
        }
        self.calls = {
            'branch_trial': {0x8001DF04, 0x8001E02C},
            'scalar_branch': {0x80080AD0},
            'write_program': set(), 'wait_beam_line': set(),
        }

    def test_complete_path(self):
        check_layout(self.symbols, self.calls)

    def test_window_must_include_return(self):
        self.symbols['branch_trial'] = (0x80080AD0, 1024)
        with self.assertRaisesRegex(ValueError, 'exceeds'):
            check_layout(self.symbols, self.calls)

    def test_helper_cannot_evict_warmed_lines(self):
        self.symbols['wait_beam_line'] = (0x80084B00, 0x54)
        with self.assertRaisesRegex(ValueError, 'shares I-cache'):
            check_layout(self.symbols, self.calls)

    def test_new_transitive_call_needs_audit(self):
        self.calls['wait_beam_line'].add(0x80080C40)
        with self.assertRaisesRegex(ValueError, 'unaudited call'):
            check_layout(self.symbols, self.calls)

    def test_inlining_does_not_bypass_preparation(self):
        self.calls['scalar_branch'].clear()
        with self.assertRaisesRegex(ValueError, 'no longer calls'):
            check_layout(self.symbols, self.calls)

    def test_new_measurement_call_needs_audit(self):
        self.calls['branch_trial'].add(0x80012340)
        with self.assertRaisesRegex(ValueError, 'call path changed'):
            check_layout(self.symbols, self.calls)
