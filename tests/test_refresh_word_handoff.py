"""Exercise the RWR1 last eligible slot and downstream cadence."""

import unittest

from check_refresh_word_handoff import chain_extra


class RefreshWordHandoff(unittest.TestCase):
    def test_refresh_after_last_word_admission(self):
        for words, last in ((2, 22), (3, 44), (8, 154)):
            with self.subTest(words=words):
                self.assertEqual(chain_extra(words, 0, last), (81, words))
                self.assertEqual(chain_extra(words, 0, last + 1), (0, 0))

    def test_victim_release_and_successor_rounding(self):
        self.assertEqual(chain_extra(2, 0, 12), (66, 2))
        self.assertEqual(chain_extra(2, 0, 13), (68, 2))
        self.assertEqual(chain_extra(2, 2, 12), (63, 2))
        self.assertEqual(chain_extra(2, 4, 12), (60, 2))
        self.assertEqual(chain_extra(2, 0, 21), (80, 2))
        self.assertEqual(chain_extra(8, 0, 21), (81, 2))
