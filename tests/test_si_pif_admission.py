"""Exercise PXR1 trigger safety over paths, including unseen optional skips."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_si_pif_admission as pif


# Allow arbitrary repetition and unknown outcomes. Even this superset
# must exclude both sources of consecutive ineligible positions.
GRAPH = {
    "head": [(pif.HEAD + "x" + pif.CALL, "block")],
    "block": [(pif.block(long, last), after)
              for long in (False, True)
              for last, after in ((False, "block"), (True, "call"), (True, "out"))],
    "call": [(prefix + pif.CALL, "block") for prefix in ("", "x")],
    "out": [("xxxx-xxxx", "wire"), ("xxxxx-xxx", "wire")],
    "wire": [(s, after) for s in pif.EXCHANGES for after in ("next", "last")],
    "next": [("xxx", "wire")],
    "last": [(pif.RETURN, "head")],
}


def before(label, size):
    if size <= 0:
        yield ""
        return
    for predecessor, edges in GRAPH.items():
        for text, after in edges:
            if after == label:
                for prefix in before(predecessor, size - len(text)):
                    yield prefix + text[-size:]


def lock_bound(short, long):
    # Start just after sampling any eligible word. A '-' resets the
    # prompt streak. The first x after it accepts the deferred read.
    states = {(s[i:], end, None) for edges in GRAPH.values() for s, end in edges
              for i in range(len(s)) if s[i] != "-"}
    for n in range(128):
        remaining = set()
        for path, end, streak in states:
            if path[0] != "x" and n:
                remaining.add((path[1:], end, 0))
            if path[0] != "-" and streak not in (short, long):
                remaining.add((path[1:], end, None if streak is None else streak + 1))
        states = set()
        for path, end, streak in remaining:
            if path:
                states.add((path, end, streak))
            else:
                states.update((s, after, streak) for s, after in GRAPH[end])
        if not states:
            return n
    return 128


class AdmissionTests(unittest.TestCase):
    def test_only_two_double_blocks(self):
        for label, edges in GRAPH.items():
            for s, end in edges:
                for child, _ in GRAPH[end]:
                    for i in range(len(s)):
                        if "x" not in (s + child)[i:i+2]:
                            self.assertIn((label, i), {("head", 0), ("wire", 0)})

    def test_short_lock_excludes_double_blocks(self):
        for k in (1, 2, 3, 4, 5, 166, 167):
            short, long = pif.selector(k)
            for label in ("head", "wire"):
                for history in before(label, long + k):
                    if history[long] == "-":  # The guard itself must be eligible.
                        continue
                    h = history[:long]
                    self.assertIn("-", h, (k, history))
                    self.assertFalse(h[-short-1] != "x" and "-" not in h[long-short:], (k, history))

    def test_short_lock_is_bounded(self):
        for args in set(map(pif.selector, (1, 2, 3, 4, 5, 166, 167))):
            self.assertLess(lock_bound(*args), 127)

    def test_long_lock_is_unique_and_bounded(self):
        for pos in (63, 64, 75, 76, 77, 78):
            for sig in pif.signatures(pos):
                history = f"{sig:028b}".replace("0", "x").replace("1", "-")
                matches = set()
                for label, edges in GRAPH.items():
                    for s, _ in edges:
                        for i in range(len(s)):
                            if s[i] == "-":
                                continue
                            for prefix in before(label, 28 - i):
                                if pif.compatible((prefix + s[:i])[-28:], history):
                                    matches.add((label, i))
                self.assertEqual(matches, {("wire", pos) if pos < 74 else ("last", pos - 74)})
        # At most six calls of sixteen blocks and fifteen exchanges.
        maximum = 70 + 2 + 6 * (5 + 16 * 97) + 9 + 15 * 77 + 2
        self.assertLess(maximum + 28, 12288)

    def test_wrong_transfer_of_delay(self):
        # Hardware reverse +600, two positions blocked. Same first
        # recovery as a prompt write followed by a delayed read.
        row = [0] * 55
        row[:4] = 1, 576, 49, 0
        t = [0] * 43
        t[:6] = 0, 1, 3, 600, 602, 603
        t[12:16] = 1533, 1574, 1546, 1582
        t[21:26] = 0x10a0402, 0x12a042a, 0, 1500, 0x10a0402
        path = pif.HEAD[3:]
        pos = 0
        for i in range(17):
            while path[pos] == "-":
                pos += 1
            t[26+i] = (70 + 30*i + pos) * 48
            pos += 1
        self.assertEqual(pif.row_data(row[:12] + t, 49, 52, True)["delay"], 2)
        t[12:16] = 1448, 1489, 1432, 1468
        with self.assertRaisesRegex(ValueError, "Impossible"):
            pif.row_data(row[:12] + t, 49, 52, True)

    def test_archived_direct_miss(self):
        # Original PXR1 v2 had no history. Preserve the guest rejection
        # even when the new model identifies a valid double block.
        row = [0] * 33
        row[:5] = 1, 576, 49, 0, 32
        row[12:18] = 0, 1, 3, 600, 602, 603
        row[24:28] = 1533, 1574, 1546, 1582
        result = pif.row_data(row, 25, 40, False)
        self.assertEqual((result["slot"], result["delay"], result["flags"]), (1560, 2, 32))
        row[26:28] = 1432, 1468
        with self.assertRaisesRegex(ValueError, "common admission"):
            pif.row_data(row, 25, 40, False)

    def test_early_wr64b_requires_a_deferral_for_the_new_trigger(self):
        self.assertLess(lock_bound(0, 128), 127)
        row = [0] * 55
        row[1:4] = 480, 0, 1
        row[12:18] = 0, 1, 3, 480, 481, 483
        row[24:28] = 2788, 2829, 2800, 2836
        row[33:38] = 0, 128, 0, 6, 1
        self.assertEqual(pif.row_data(row, 5, 40, False)["delay"], 0)
        row[36:38] = 11, 0
        with self.assertRaisesRegex(ValueError, "guard history"):
            pif.row_data(row, 5, 40, False)
        row[34] = 11
        self.assertEqual(pif.row_data(row, 5, 40, False)["delay"], 0)

    def test_settled_adjacent_control(self):
        self.assertEqual({s.index("x") for s in pif.paths(63, 167)}, {0})
        self.assertEqual({s.index("x") for s in pif.paths(64, 167)}, {0, 1, 2})

    def test_first_variable_word_from_either_terminal_guard(self):
        first_pair = ({(0, 0), (0, 1)}, {(0, 0), (1, 0)}, {(0, 0)})
        for cell in range(12):
            guard, age, dma = pif.variable_trigger(cell)
            distance = age // pif.PERIOD - 9 + dma
            self.assertEqual(guard + distance, 158 + cell // 2 % 3)
            pairs = {(d, e) for path in pif.paths(guard, distance)
                     for d, e in ((0, 0), (0, 1), (1, 0), (1, 1))
                     if pif.compatible(path, "-" * d + "x" + "-" * e + "x")}
            self.assertEqual(pairs, first_pair[cell // 2 % 3])
