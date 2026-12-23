#!/usr/bin/env python3
"""Decode the BBS1 beam bank and CPU load spacing capture from #2840."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox


ID = 2840
HEADER = "magic version stride count flags source load scanout origin budget line rows skip".split()
EDGE = "lo hi vi status mem dram_lo dram_hi ri".split()
LIVE = "beam_lo beam_hi offer open0 open1 open2 elapsed loads checksum origin length release offer_hi".split()
RESULT = "visit phase spacing arm flags final_status final_mem final_dram final_len bytes_lo bytes_hi".split()
ARMS = ("dma-off", "halted-dmem", "halted-imem", "running-imem")
FORWARD = [(phase, spacing, arm) for phase in (0, 3) for spacing in range(3) for arm in range(len(ARMS))]
PLAN = FORWARD + FORWARD[::-1]


def count_delta(later, earlier):
    return (later - earlier) & 0xffffffff


def signed(word):
    return word - 2**32 if word >= 2**31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, 0, 0):
            raise ValueError("expected the #2840 BBS1 mailbox")
    header_size = 4 * len(HEADER)
    stride = 4 * (2 * len(EDGE) + len(LIVE) + len(RESULT))
    if len(data) < header_size:
        raise ValueError("short BBS1 header")
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["line"], header["budget"], header["skip"]) != (
            0x42425331, 1, stride, 522, 12000, 4088):
        raise ValueError("unsupported BBS1 layout or DMA geometry")
    if header["count"] > len(PLAN) or len(data) != header_size + header["count"] * stride:
        raise ValueError("BBS1 size disagrees with the visit count")
    rows = []
    for i in range(header["count"]):
        fields = struct.unpack_from(f">{stride // 4}I", data, header_size + i * stride)
        sample = dict(zip(LIVE + RESULT, fields[2 * len(EDGE):], strict=True))
        sample["before"] = dict(zip(EDGE, fields[:len(EDGE)], strict=True))
        sample["after"] = dict(zip(EDGE, fields[len(EDGE):2 * len(EDGE)], strict=True))
        if (sample["phase"], sample["spacing"], sample["arm"]) != PLAN[i] or sample["visit"] != i // len(FORWARD):
            raise ValueError(f"unexpected BBS1 arm {i}")
        sample["arm"] = ARMS[sample["arm"]]
        sample["bytes_lo"] = signed(sample["bytes_lo"])
        sample["bytes_hi"] = signed(sample["bytes_hi"])
        if sample["loads"]:
            sample["opening_age"] = [count_delta(sample["open2"], sample[key]) for key in ("beam_hi", "beam_lo")]
            sample["offer_age"] = [count_delta(sample["offer"], sample["beam_hi"]),
                                   count_delta(sample["offer_hi"], sample["beam_lo"])]
        if sample["loads"] and sample["bytes_lo"] >= 0:
            sample["bytes_per_load"] = [sample[key] / sample["loads"] for key in ("bytes_lo", "bytes_hi")]
        rows.append(sample)
    return {"mailbox": mailbox, "header": header, "rows": rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="write the complete decoded capture")
    parser.add_argument("--check", action="store_true", help="require a complete capture with clean guest guards")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    header, rows = report["header"], report["rows"]
    print(f"BBS1 {len(rows)}/{len(PLAN)} visits, guest guard flags 0x{header['flags']:x}")
    print("visit phase extra clocks arm          loads       bytes       bytes/load  guards")
    for row in rows:
        ratio = row.get("bytes_per_load")
        bounds = f"{ratio[0]:.2f}–{ratio[1]:.2f}" if ratio else "—"
        print(f"{row['visit']:>5} {row['phase']:>5} {row['spacing']:>12} {row['arm']:<12} {row['loads']:>5} "
              f"{row['bytes_lo']:>5}–{row['bytes_hi']:<5} {bounds:>15}  0x{row['flags']:x}")
    if args.check:
        mailbox = report["mailbox"]
        passed = True
        if mailbox is not None:
            kind, value, lower, upper = mailbox["result"]
            passed = kind == 1 or (kind == 8 and signed(lower) <= signed(value) <= signed(upper))
        return int(len(rows) != len(PLAN) or header["flags"] != 0 or any(row["flags"] for row in rows) or
                   not passed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
