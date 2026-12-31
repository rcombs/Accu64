"""Compile the real ROM builder/scorer and challenge signed address generation."""
import json
import os
from pathlib import Path
import subprocess
import struct
from tempfile import TemporaryDirectory
import unittest

from tools import check_rsp_offsets as packet
from tools.check_semantics import LOG
from tests.test_raw_text import frame

ROOT = Path(__file__).resolve().parents[1]


def build_native(directory):
    path = Path(directory)
    (path / "rdk.h").write_text("")
    target = path / "rsp-offsets"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-function", "-I", str(path), "-I", str(ROOT / "src"),
                    str(ROOT / "tests/rsp_offset_native.c"), "-o", str(target)], check=True)
    return target


class RSPDisplacements(unittest.TestCase):
    def test_signed_control_and_unsigned_counterexample_reach_rom_verdict(self):
        with TemporaryDirectory() as directory:
            executable = build_native(directory)
            for store in (False, True):
                direction = "store" if store else "load"
                control = json.loads(subprocess.check_output([executable, direction, "signed"]))
                mutant = json.loads(subprocess.check_output([executable, direction, "unsigned"]))
                self.assertEqual((control["kind"], control["failures"], control["arms"]), (1, 0, 60))
                self.assertEqual(control["checks"], 60 * 1025 + 1)
                self.assertEqual(mutant["kind"], 2)
                self.assertGreater(mutant["failures"], 0)
                failures = []
                for arm, (good, bad) in enumerate(zip(control["samples"], mutant["samples"], strict=True)):
                    self.assertEqual(good[:4], bad[:4])
                    opcode, base, signed, unsigned, changed = bad
                    kind = arm // 5
                    offset = (-64, -1, 0, 1, 63)[arm % 5]
                    scale = 1 << kind if kind <= 3 else 8 if kind in (6, 7) else 16
                    self.assertEqual(opcode & 127, offset & 127)
                    self.assertEqual(signed, (base + offset * scale) & 4095)
                    self.assertEqual(unsigned, (base + (offset & 127) * scale) & 4095)
                    self.assertEqual(good[-1], 0)
                    observable = offset < 0 and (store or kind != 10)  # LWV is a no-op.
                    self.assertEqual(bool(changed), observable, (direction, arm, bad))
                    if changed:
                        failures.append(arm)
                self.assertEqual(len(failures), 24 if store else 22)
                stopped = json.loads(subprocess.check_output([executable, direction, "timeout"]))
                self.assertEqual((stopped["kind"], stopped["failures"], stopped["arms"]), (2, 2, 3))


def synthetic_packet(store):
    ident = 2132 + store
    data = packet.HEADER.pack(0x52564f31, 1, ident, store, 60, packet.STRIDE, 60, 1024)
    data += LOG.pack(61501, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, ident, 0)
    for arm in range(60):
        kind, off = divmod(arm, 5)
        offset = packet.OFFSETS[off]
        base, element, vt = (0xdead0fff, 2, 31) if off & 1 else (7, 0, 7)
        scale = 1 << kind if kind <= 3 else 8 if kind in (6, 7) else 16
        instruction = (0xe8000000 if store else 0xc8000000) | (1 << 21) | (vt << 16) | (kind << 11) | (element << 7) | (offset & 127)
        data += packet.META.pack(instruction, base, (base + offset * scale) & 4095,
                                 (base + (offset & 127) * scale) & 4095, 1, 0, 0xffffffff, 0, 0, 0)
        data += packet.WORDS.pack(*range(1024))
    return data


class RSPDisplacementPackets(unittest.TestCase):
    def test_large_capture_and_terminal_transport(self):
        for store in (0, 1):
            raw = synthetic_packet(store)
            self.assertEqual(len(raw), 248256)
            parsed = packet.decode(frame(raw, 2132 + store), 2132 + store)
            self.assertFalse(packet.check(parsed))
            self.assertEqual(parsed["count"], 60)
            self.assertEqual(parsed["samples"][-1]["dmem_words"][-1], 1023)

    def test_rejects_truncated_and_misidentified_samples(self):
        raw = synthetic_packet(0)
        for bad in (raw[:-1], raw + b"x", bytes(4) + raw[4:]):
            with self.assertRaises(ValueError):
                packet.decode(bad)
        bad = bytearray(raw)
        struct.pack_into(">I", bad, 96 + 8, 0)  # First signed address.
        with self.assertRaisesRegex(ValueError, "metadata"):
            packet.decode(bad)

    def test_inconsistent_mismatch_metadata_cannot_hide_a_failure(self):
        raw = bytearray(synthetic_packet(1))
        struct.pack_into(">I", raw, 96 + 20, 1)
        struct.pack_into(">3I", raw, 96 + 24, 0, 0, 1)
        with self.assertRaisesRegex(ValueError, "did not reach"):
            packet.decode(raw)


if __name__ == "__main__":
    unittest.main()
