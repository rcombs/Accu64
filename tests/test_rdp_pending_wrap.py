import unittest

from tools.check_rdp_pending_wrap import HEADER, MODES, ROW, SCORED_SIZE, STATES, VISITS, WARMUP_SIZE, WRITES, decode, summary


def packet(setup, *, version=3):
    size = WARMUP_SIZE if version in (3, 7) else SCORED_SIZE
    raw = bytearray(size)
    HEADER.pack_into(raw, 0, 0x52505731, version, 1, setup, 1, 0, VISITS,
                     len(MODES), 0x266000, 0x264800, 13728, 5728, *([0] * 10), 8, 0)
    return raw


class PendingWrapWarmupTests(unittest.TestCase):
    def test_setup_rejection_has_no_trials_or_warmup(self):
        for version in (2, 3, 7):
            with self.subTest(version=version):
                decoded = decode(packet(1, version=version))
                self.assertEqual(decoded["trials"], [])
                self.assertIsNone(decoded.get("warmup"))
                self.assertEqual(decoded["device_entry"]["si"], 8)
                self.assertEqual(summary(decoded), {})

    def test_phase_walk_keeps_the_warmup_packet_layout(self):
        decoded = decode(packet(1, version=7))
        self.assertEqual(decoded["poll_steps"], [193] * 7 + [185])
        self.assertNotIn("cache_layout", decoded)

    def test_warmup_timeout_retains_last_state(self):
        raw = packet(3)
        warmup = [0] * (ROW.size // 4)
        warmup[0] = MODES.index("drained_wrap")
        first_state = 18 + 4 * len(WRITES)
        yielded = (1568, 1612, 0x266000, 0x266000, 0x266000, 0x482, 0, 0x143, 0)
        resumed = (2454, 2499, 0x266000, 0x266000, 0x266000, 0x482, 0, 0x343, 0)
        settled = (2096721, 2096761, 0x264800, 0x265e60, 0x265e58, 0x160, 0, 0x343, 0)
        for state, values in (("yielded", yielded), ("resumed", resumed), ("settled", settled)):
            offset = first_state + STATES.index(state) * len(values)
            warmup[offset:offset + len(values)] = values
        ROW.pack_into(raw, SCORED_SIZE, *warmup)
        decoded = decode(raw)
        self.assertEqual(decoded["attempts"], 0)
        self.assertEqual(decoded["trials"], [])
        self.assertEqual(decoded["warmup"]["completed"], 0)
        states = decoded["warmup"]["states"]
        self.assertEqual((states["yielded"]["sp"], states["resumed"]["sp"]), (0x143, 0x343))
        self.assertEqual(states["settled"]["current"], 0x265e58)
        self.assertEqual(states["settled"]["mi"], 0)
