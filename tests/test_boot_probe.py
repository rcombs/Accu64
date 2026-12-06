"""Exercise both IPL3 snapshot formats and the same-boot text reader."""

import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

from tools import prepare_boot_probe as probe


ROOT = Path(__file__).resolve().parents[1]


def batch(generation, rows):
    return "\n".join([f"ACCU64/1 BEGIN {generation} {len(rows)}",
                      *rows, f"ACCU64/1 END {generation}"]) + "\n"


def snapshot_rows(prefix, ids, values, stamp_id, stamp):
    return [f"ACCU64/1 {stamp_id} MATCH {stamp:08x} {stamp:08x} {stamp:08x} boot.{prefix}.stamp",
            *(f"ACCU64/1 {i} OBSERVED {values.get(name, 0):08x} 00000000 00000000 boot.{prefix}.{name}"
              for name, i in ids.items())]


class BootProbeTests(unittest.TestCase):
    def test_legacy_and_extended_dmem_records(self):
        previous = json.loads((ROOT / "docs/boot-stage1-ares-smoke.json").read_text())
        legacy = bytes.fromhex("".join(previous["arms"]["variant"]["words"][1:]))
        values = dict.fromkeys(probe.FIELDS, 0)
        values.update(vi_h_sync=0x7ff, vi_burst=1, cp0_badvaddr=0xffffffff,
                      count_begin=0xfffffff0, count_end=0x10)
        extended = struct.pack(">15I", probe.STAMP, *values.values())
        with TemporaryDirectory() as tmp:
            p = Path(tmp) / "snapshot"
            p.write_bytes(legacy)
            self.assertEqual(probe.decode(p)["count_span"], 430)
            p.write_bytes(bytes(probe.OFFSET) + extended + bytes(4096 - probe.OFFSET - len(extended)))
            report = probe.decode(p)
            self.assertEqual(report["words"], values)
            self.assertEqual(report["count_span"], 32)
        self.assertEqual(probe.CLEAR_FROM, 0x50)

    def test_both_snapshots_must_come_from_one_report(self):
        stage1 = snapshot_rows("stage1", probe.STAGE1_IDS, {"vi_h_sync": 0x7ff, "vi_burst": 1},
                               probe.STAMP_ID, probe.STAMP)
        elf = snapshot_rows("entry", probe.ELF_IDS, {"vi_h_sync": 0x7ff}, 100, 0x41434254)
        elf.extend(["ACCU64/1 108 OBSERVED 00010000 00000000 00000000 boot.entry.flags_metadata",
                    "ACCU64/1 184 MATCH 000007ff 000007ff 000007ff boot.entry.vi-h-sync-reset"])
        with TemporaryDirectory() as tmp:
            p = Path(tmp) / "console.txt"
            p.write_text(batch(1, stage1) + batch(2, elf))
            with self.assertRaisesRegex(ValueError, "single Accu64 batch"):
                probe.read_report(p)
            p.write_text(batch(3, stage1 + elf))
            read = probe.read_report(p)
            self.assertEqual(read["generation"], 3)
            self.assertTrue(read["matching"]["vi_h_sync"])
            self.assertFalse(read["matching"]["vi_burst"])


if __name__ == "__main__":
    unittest.main()
