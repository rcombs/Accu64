#!/usr/bin/env python3
"""Decode SDC1 SI DMA and independent DPC clock observations."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = """magic version profile expected count flags stride ram code write_pc
saved_dram saved_mask saved_status saved_vi saved_ri restored_dram restored_mask
restored_status restored_vi restored_ri has_packet""".split()
HEADER += [f"{name}_{i}" for name in ("saved_pif", "restored_pif") for i in range(16)]
ROW = """order flags generation si_before mi_before compare compare_after cause cause_after
si_done mi_done cursor_done si_ack mi_ack ri_after guards
delta origin phase place delay command word bank_lo bank_hi bank open0 open1 open2 open_clock
launch_clock launch_count before_clock before_count seed after_count cursor data after_clock
status after_cause irq_lo irq_hi irq_clock irq_seen before_cause repair_count final_clock final_count
done data_clock reserved""".split()
ROW += [f"word_{i}" for i in range(16)]
PLACEMENTS = ("before", "early", "pickup", "transfer", "late", "after")


def signed(value, bits):
    half = 1 << (bits - 1)
    return (value + half) % (2 * half) - half


def load(path):
    raw = Path(path).read_bytes()
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", raw), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x53444331, 1, 4 * len(ROW)):
        raise ValueError("Invalid SDC1 header")
    rows = [dict(zip(ROW, words, strict=True))
            for words in struct.iter_unpack(f">{len(ROW)}I", raw[4 * len(HEADER):])]
    if len(rows) != header["count"] or len(rows) > header["expected"]:
        raise ValueError("Incorrect SDC1 row count")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (4072, header["profile"]):
        raise ValueError("SDC1 selection differs from the packet")
    return header, rows


def measure(header, row):
    row["shift"] = signed(row["delta"], 32)
    row["direction"] = {4: "RD64", 16: "WR64"}.get(row["command"])
    if not row["done"]:
        return
    row["placement"] = PLACEMENTS[row["place"]]
    row["cut_clocks"] = [signed(row[k] - row["launch_clock"], 24) for k in ("before_clock", "after_clock")]
    row["data_return_clock"] = signed(row["data_clock"] - row["launch_clock"], 24)
    row["irq_dpc_ticks"] = signed(row["irq_clock"] - row["launch_clock"], 24) if row["irq_seen"] else None
    row["cursor_offset"] = row["cursor"] - header["ram"]
    row["cursor_final_offset"] = row["cursor_done"] - header["ram"]
    row["bank_width"] = signed(row["bank_hi"] - row["bank_lo"], 32)
    row["opening_after_bank"] = signed(row["open0"] - row["bank_hi"], 32)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete guest pass")
    args = parser.parse_args()
    header, rows = load(args.packet)
    for row in rows:
        measure(header, row)
    print(json.dumps({"header": header, "rows": rows}, indent=2))
    if args.check and (header["count"] != header["expected"] or not rows or header["flags"] or
                       any(row["flags"] or not row["done"] for row in rows)):
        parser.exit(1, "SDC1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
