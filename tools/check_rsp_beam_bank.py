#!/usr/bin/env python3
"""Decode the BBS1 beam bank and CPU load spacing capture from #2840."""

import argparse
from collections import defaultdict
from itertools import product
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
PREFIX_LOADS = 36
CAUSE_TRAIN_SAMPLES = 21
PREFIX_TRANSFERS = ("parked", "packed", "packed +64")
FORWARD = [(phase, spacing, arm) for phase in (0, 3) for spacing in range(3) for arm in range(len(ARMS))]
PLACEMENT = [(phase, spacing, place * len(ARMS) + arm) for phase in (0, 3) for spacing in range(3)
             for place in range(len(PLACES)) for arm in range(2)]
GEOMETRY = [(phase, spacing, layout * len(ARMS) + 1) for phase in (0, 3) for spacing in range(3)
            for layout in range(len(TRANSFERS))]
PREFIX = [(phase, spacing, arm, loads) for phase in (0, 3) for spacing in range(3)
          for arm in (0, 5, 9) for loads in range(1, PREFIX_LOADS + 1)]


def count_delta(later, earlier):
    return (later - earlier) & 0xffffffff


def add_first_high(row):
    start, half_stamp = row["high_stamp"]
    half = count_delta(half_stamp, start) - 1
    bits = tuple((word >> 10) & 1 for word in row["cause_train"])
    first = sum(1 for bit in bits if not bit)
    if (len(bits) != CAUSE_TRAIN_SAMPLES or half not in (0, 1) or not 0 < first < CAUSE_TRAIN_SAMPLES or
            bits != (0,) * first + (1,) * (CAUSE_TRAIN_SAMPLES - first)):
        raise ValueError(f"invalid BBR1 Cause transition at row {row['index']}")
    offset = half + 4 + first
    if (count_delta(row["beam_hi"], start) != offset // 2 or
            count_delta(row["beam_lo"], start) != (offset - 1) // 2 or row["actual_phase"] != row["phase"]):
        raise ValueError(f"invalid BBR1 first-high stamp at row {row['index']}")
    opening = 2 * count_delta(row["open2"], start) + row["opening_half"] - offset
    row.update(first_high_index=first, first_high_count=row["beam_hi"], first_high_half=offset % 2,
               open_after_first_high_clocks=opening, load_after_first_high_clocks=opening + 7)


def signed(word):
    return word - 2**32 if word >= 2**31 else word


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"]) != (ID, 0) or mailbox["parameter"] not in (0, 1, 2, 3, 4):
            raise ValueError("expected the #2840 BBS1 mailbox")
    header_size = 4 * len(HEADER)
    stride = 4 * (2 * len(EDGE) + len(LIVE) + len(RESULT))
    if len(data) < header_size:
        raise ValueError("short BBS1 header")
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", data), strict=True))
    prefix = header["version"] == 5
    budget = PREFIX_LOADS if prefix else 12000
    if (header["magic"], header["stride"], header["line"], header["budget"], header["skip"]) != (
            0x42425331, stride, 522, budget, 4088) or header["version"] not in (1, 2, 3, 4, 5):
        raise ValueError("unsupported BBS1 layout or DMA geometry")
    if mailbox and mailbox["parameter"] != header["version"] - 1:
        raise ValueError("BBS1 packet differs from the mailbox selection")
    placement = header["version"] == 2
    geometry = header["version"] >= 3
    forward = PREFIX if prefix else GEOMETRY if geometry else PLACEMENT if placement else FORWARD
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
        if prefix:
            names = PREFIX_TRANSFERS
            expected = [source, 0, source, 0, source + 64, 0]
        elif header["version"] == 4:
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
        if (sample["phase"], sample["spacing"], sample["arm"]) != plan[i][:3] or sample["visit"] != i // len(forward):
            raise ValueError(f"unexpected BBS1 arm {i}")
        if prefix:
            sample["prefix"] = plan[i][3]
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


def prefix_differences(rows):
    """Pair short runs with matched phases and retain their cursor uncertainty."""
    groups = defaultdict(list)
    for row in rows:
        if not row["flags"]:
            groups[row["transfer"], row["phase"], row["spacing"], row["prefix"]].append(row)

    for (transfer, phase, spacing, n), ends in groups.items():
        controls = [("step", transfer, spacing, n - 1)]
        if spacing == 2:
            controls.append(("spacing", transfer, 1, n))
        if transfer == "packed":
            controls.append(("placement", "packed +64", spacing, n))
        for label, prior_transfer, prior_spacing, prior_n in controls:
            for a, b in product(groups.get((prior_transfer, phase, prior_spacing, prior_n), ()), ends):
                lo = max(a["opening_age"][0], b["opening_age"][0])
                hi = min(a["opening_age"][1], b["opening_age"][1])
                cursors = [[r["before"]["dram_lo"], r["before"]["dram_hi"]] for r in (a, b)]
                cursor_lo = max(c[0] for c in cursors)
                cursor_hi = min(c[1] for c in cursors)
                exact = cursors[0] == cursors[1]
                if lo > hi or cursor_lo > cursor_hi or (label == "step" and not exact):
                    continue
                yield dict(kind=label, transfer=transfer, control=prior_transfer, phase=phase, spacing=[prior_spacing, spacing],
                           prefix=[prior_n, n], visits=[a["visit"], b["visit"]], opening_age=[lo, hi],
                           cursors=cursors, exact_cursor=exact, ri_before=[a["before"]["ri"], b["before"]["ri"]],
                           ri_after=[a["after"]["ri"], b["after"]["ri"]], count=b["elapsed"] - a["elapsed"])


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
    header, rows = report["header"], report["rows"]
    if args.json:
        if header["version"] == 5:
            report["prefix_differences"] = list(prefix_differences(rows))
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"BBS1 {len(rows)}/{report['expected']} visits, guest guard flags 0x{header['flags']:x}")
    if "load_pc" in header:
        print(f"Load PC 0x{header['load_pc']:08x}")
    print("visit phase extra clocks arm               CPU       loads       bytes       bytes/load  guards" +
          ("  prefix target  elapsed Count" if header["version"] == 5 else ""))
    for row in rows:
        ratio = row.get("bytes_per_load")
        bounds = f"{ratio[0]:.2f}–{ratio[1]:.2f}" if ratio else "—"
        name = row.get("transfer", row["arm"])
        prefix = f"  {row['prefix']:>13}  {row['elapsed']:>13}" if "prefix" in row else ""
        print(f"{row['visit']:>5} {row['phase']:>5} {row['spacing']:>12} {name:<12} "
              f"0x{row.get('cpu', header['load']):06x} {row['loads']:>5} "
              f"{row['bytes_lo']:>5}–{row['bytes_hi']:<5} {bounds:>15}  0x{row['flags']:x}{prefix}")
    if args.check:
        mailbox = report["mailbox"]
        passed = True
        if mailbox is not None:
            kind, value, lower, upper = mailbox["result"]
            passed = kind == 1 or (kind == 8 and signed(lower) <= signed(value) <= signed(upper))
        return int(len(rows) != report["expected"] or header["flags"] != 0 or any(row["flags"] for row in rows) or
                   any(row.get("prefix", row["loads"]) != row["loads"] for row in rows) or
                   not passed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
