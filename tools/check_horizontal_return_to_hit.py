#!/usr/bin/env python3
"""Decode RHT1 warm-subtracted recovery and isolated first-demand intervals."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from scope_mailbox import decode as mailbox

MAGIC = b"RHT1"
MODES = ("empty-v", "closed-h", "visible")
OPERATIONS = ("alu", "lw", "lwc1", "sw", "first")
FORMS, CELLS, REPEATS = 37, 148, 2
HEADER = struct.Struct(">4s58I")
ROW = struct.Struct(">52I")
CUTS = tuple((0, op, gap, False) for op in OPERATIONS[:4] for gap in range(5)) + tuple(
    (1, op, gap, False) for op in ("alu", "lwc1") for gap in range(5)
) + ((0, "first", 0, False), (1, "first", 0, False)) + tuple(
    (0, op, gap, True) for op in ("alu", "lw") for gap in (0, 3)
) + ((0, "first", 0, True),)


def decode(data):
    if data[:4] == b"ASMB":
        info, data = mailbox(data)
        if info["id"] not in (1593, 1594) or info["parameter"] != 0 or info["status"]:
            raise ValueError("Expected the #1593 or #1594 cold mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RHT1 header")
    magic, version, stride, count, complete, flags, elapsed, *values = HEADER.unpack_from(data)
    per_repeat = len(MODES) * CELLS
    if (magic, stride) != (MAGIC, ROW.size) or version not in (1, 2) or count not in (per_repeat, REPEATS * per_repeat):
        raise ValueError("Unsupported RHT1 layout")
    if (version == 1 and complete > count or version == 2 and
        (count != REPEATS * per_repeat or not count < complete <= count + 192)
        or len(data) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid RHT1 packet size")
    keys = ("worker", "body", "close", "hit", "primer", "scan", "line_base", "age", "before", "after")
    packet = dict(zip(keys, values[:10], strict=True))
    packet.update(count=count, complete=complete, flags=flags, elapsed_count=elapsed)
    packet["video"] = {name: values[10 + 14 * i:24 + 14 * i] for i, name in enumerate(MODES)}
    packet["rows"] = []
    packet["supplementary"] = []
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        mode, visit, ordinal, line, demand, lead, op, gap, cold, phase = words[:10]
        if index >= count:
            if visit >= REPEATS or ordinal >= CELLS:
                raise ValueError(f"Unexpected RHT1 supplementary visit {index}")
            expected_mode, expected_visit, expected, cell = 2, visit, ordinal, index - count
        else:
            expected_mode, rem = divmod(index, count // len(MODES))
            expected_visit, cell = divmod(rem, CELLS)
            expected = CELLS - 1 - cell if expected_visit else cell
        form, state = divmod(expected, 4)
        source, use, spacing, alternate = CUTS[form]
        expected_demand = 0x801bca00 if alternate else 0x801bc200
        if (mode, visit, ordinal, line, demand, lead, op, gap, cold, phase) != (
            expected_mode, expected_visit, expected, packet["line_base"] + 4 * (cell % 76),
            expected_demand, source, OPERATIONS.index(use), spacing, state // 2, state % 2,
        ):
            raise ValueError(f"Unexpected RHT1 visit {index}")
        packet["supplementary" if index >= count else "rows"].append(decode_row(words))
    return packet


def decode_row(words):
    mode, visit, ordinal, line, demand, lead, op, gap, cold, phase = words[:10]
    stamp, edge = words[16:22], words[26:28]
    return dict(mode=MODES[mode], visit=visit, ordinal=ordinal, line=line,
                demand=demand, lead=("lw", "lwc1")[lead], op=OPERATIONS[op], gap=gap,
                cold=bool(cold), phase=phase, flags=words[10], clocks=words[11],
                first_clocks=words[12], ri=words[13:15], backing=words[15],
                stamp=stamp, first_stamp=words[22:25], ordered=words[25], edge=edge,
                beam=words[28:31], prime=words[31:34], values=words[34:38],
                d_pre=words[38:40], d_post=words[40:42], i_pre=words[42:47], i_post=words[47:52],
                opening=[(stamp[2] - value) & 0xffffffff for value in reversed(edge)],
                late_service=mode == 2 and bool(cold) and words[11] >= 80)


def summary(rows):
    hist = {}
    indexed = {(r["mode"], r["visit"], r["ordinal"]): r for r in rows}
    for r in rows:
        if r["flags"]:
            continue
        mode, visit, ordinal, op = (r[k] for k in ("mode", "visit", "ordinal", "op"))
        key = f"{mode}/{r['demand']:08x}/{r['lead']}/{op}/{r['gap']}"
        group = hist.setdefault(key, {"warm": Counter(), "cold": Counter(), "signed": Counter(), "late": Counter(),
                                       "unmatched": 0})
        group["cold" if r["cold"] else "warm"][r["first_clocks"] if op == "first" else r["clocks"]] += 1
        if r["late_service"]:
            group["late"][r["first_clocks"] if op == "first" else r["clocks"]] += 1
        if not r["cold"] or op in ("alu", "first"):
            continue
        warm = indexed.get((mode, visit, ordinal - 2))
        alu_form = 20 + r["gap"] if r["lead"] == "lwc1" else r["gap"]
        if r["demand"] == 0x801bca00:
            alu_form = 32 + (r["gap"] != 0)
        alu_ordinal = 4 * alu_form + r["phase"]
        alu = indexed.get((mode, visit, alu_ordinal + 2))
        alu_warm = indexed.get((mode, visit, alu_ordinal))
        quartet = (r, warm, alu, alu_warm)
        if (any(sample is None or sample["flags"] or sample["late_service"] for sample in quartet) or
                max(sample["opening"][0] for sample in quartet) > min(sample["opening"][1] for sample in quartet)):
            group["unmatched"] += 1
            continue
        delta = r["clocks"] - warm["clocks"] - alu["clocks"] + alu_warm["clocks"]
        group["signed"][delta] += 1
    return hist


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require a complete packet and passing witnesses")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    rows = data.pop("rows")
    supplementary = data.pop("supplementary")
    data["row_flags"] = Counter(r["flags"] for r in rows + supplementary)
    data["additional_visits"] = len(supplementary)
    data["timing"] = summary(rows)
    if args.rows:
        data["rows"] = rows
        if supplementary:
            data["supplementary"] = supplementary
    print(json.dumps(data, indent=2))
    return args.check and (data["flags"] != 0 or len(rows) != data["count"]
                           or any(r["flags"] for r in rows + supplementary))


if __name__ == "__main__":
    raise SystemExit(main())
