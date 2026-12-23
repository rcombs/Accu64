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
PLACES = ("same bank", "other bank", "other device")
TRANSFERS = ("skip 4088", "packed", "packed +64")
HALF_OFFSETS = (56, 64, 72)
FORWARD = [(phase, spacing, arm) for phase in (0, 3) for spacing in range(3) for arm in range(len(ARMS))]
PLACEMENT = [(phase, spacing, place * len(ARMS) + arm) for phase in (0, 3) for spacing in range(3)
             for place in range(len(PLACES)) for arm in range(2)]
GEOMETRY = [(phase, spacing, layout * len(ARMS) + 1) for phase in (0, 3) for spacing in range(3)
            for layout in range(len(TRANSFERS))]


def count_delta(later, earlier):
    return (later - earlier) & 0xffffffff


def signed(word):
    return word - 2**32 if word >= 2**31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"]) != (ID, 0) or mailbox["parameter"] not in (0, 1, 2, 3):
            raise ValueError("expected the #2840 BBS1 mailbox")
    header_size = 4 * len(HEADER)
    stride = 4 * (2 * len(EDGE) + len(LIVE) + len(RESULT))
    if len(data) < header_size:
        raise ValueError("short BBS1 header")
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", data), strict=True))
    if (header["magic"], header["stride"], header["line"], header["budget"], header["skip"]) != (
            0x42425331, stride, 522, 12000, 4088) or header["version"] not in (1, 2, 3, 4):
        raise ValueError("unsupported BBS1 layout or DMA geometry")
    if mailbox and mailbox["parameter"] != header["version"] - 1:
        raise ValueError("BBS1 packet differs from the mailbox selection")
    placement = header["version"] == 2
    geometry = header["version"] >= 3
    forward = GEOMETRY if geometry else PLACEMENT if placement else FORWARD
    plan = forward + forward[::-1]
    end = header_size + header["count"] * stride
    if header["count"] > len(plan) or len(data) != end + (28 if geometry else 16 if placement else 0):
        raise ValueError("BBS1 size disagrees with the visit count")
    if placement:
        original, bank, device, load_pc = struct.unpack_from(">4I", data, end)
        if (original, bank, device) != (header["load"], header["load"] + 0x100000, header["load"] - 0x200000):
            raise ValueError("BBS1 CPU rings do not retain the requested offsets")
        header["cpu_rings"] = dict(zip(PLACES, (original, bank, device), strict=True))
        header["load_pc"] = load_pc
    if geometry:
        *transfer, load_pc = struct.unpack_from(">7I", data, end)
        source = header["source"]
        if header["version"] == 4:
            names = tuple(f"packed +{offset}" for offset in HALF_OFFSETS)
            expected = [value for offset in HALF_OFFSETS for value in (source + offset, 0)]
        else:
            names = TRANSFERS
            expected = [source, 4088, source, 0, source + 64, 0]
        if transfer != expected:
            raise ValueError("unexpected BBS1 row spacing or split")
        header["transfers"] = dict(zip(names, zip(transfer[::2], transfer[1::2]), strict=True))
        header["load_pc"] = load_pc
    rows = []
    for i in range(header["count"]):
        fields = struct.unpack_from(f">{stride // 4}I", data, header_size + i * stride)
        sample = dict(zip(LIVE + RESULT, fields[2 * len(EDGE):], strict=True))
        sample["before"] = dict(zip(EDGE, fields[:len(EDGE)], strict=True))
        sample["after"] = dict(zip(EDGE, fields[len(EDGE):2 * len(EDGE)], strict=True))
        if (sample["phase"], sample["spacing"], sample["arm"]) != plan[i] or sample["visit"] != i // len(forward):
            raise ValueError(f"unexpected BBS1 arm {i}")
        place, arm = divmod(sample["arm"], len(ARMS))
        if placement:
            name = PLACES[place]
            sample.update(placement=name, cpu=header["cpu_rings"][name])
        if geometry:
            name = names[place]
            source, skip = header["transfers"][name]
            sample.update(transfer=name, source=source, skip=skip)
        sample["arm"] = ARMS[arm]
        sample["bytes_lo"] = signed(sample["bytes_lo"])
        sample["bytes_hi"] = signed(sample["bytes_hi"])
        if sample["loads"]:
            sample["opening_age"] = [count_delta(sample["open2"], sample[key]) for key in ("beam_hi", "beam_lo")]
            sample["offer_age"] = [count_delta(sample["offer"], sample["beam_hi"]),
                                   count_delta(sample["offer_hi"], sample["beam_lo"])]
        if sample["loads"] and sample["bytes_lo"] >= 0:
            sample["bytes_per_load"] = [sample[key] / sample["loads"] for key in ("bytes_lo", "bytes_hi")]
        rows.append(sample)
    return {"mailbox": mailbox, "header": header, "rows": rows, "expected": len(plan)}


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
    print(f"BBS1 {len(rows)}/{report['expected']} visits, guest guard flags 0x{header['flags']:x}")
    if "load_pc" in header:
        print(f"Load PC 0x{header['load_pc']:08x}")
    print("visit phase extra clocks arm               CPU       loads       bytes       bytes/load  guards")
    for row in rows:
        ratio = row.get("bytes_per_load")
        bounds = f"{ratio[0]:.2f}–{ratio[1]:.2f}" if ratio else "—"
        name = row.get("transfer", row["arm"])
        print(f"{row['visit']:>5} {row['phase']:>5} {row['spacing']:>12} {name:<12} "
              f"0x{row.get('cpu', header['load']):06x} {row['loads']:>5} "
              f"{row['bytes_lo']:>5}–{row['bytes_hi']:<5} {bounds:>15}  0x{row['flags']:x}")
    if args.check:
        mailbox = report["mailbox"]
        passed = True
        if mailbox is not None:
            kind, value, lower, upper = mailbox["result"]
            passed = kind == 1 or (kind == 8 and signed(lower) <= signed(value) <= signed(upper))
        return int(len(rows) != report["expected"] or header["flags"] != 0 or any(row["flags"] for row in rows) or
                   not passed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
