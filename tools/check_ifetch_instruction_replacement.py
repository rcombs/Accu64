#!/usr/bin/env python3
"""Check SIL2 executed tags, replacement readback and timing witnesses."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct
import sys

import check_ifetch_count_epoch_edge as sce
from check_ifetch_instruction_latch import TAGS, TAG_OPCODE, mirror_word
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">86I")
ROW = Struct(">43I2i10I")
PROFILES = range(0x182, 0x188)
TARGETS = (sce.RAM, sce.DMEM, sce.IMEM)
PATCH, DISJOINT, PREINSTALLED = range(3)
MARKER = 0x7C8A
CELLS = list(product(range(2), range(2), (6, 7), range(1, 5), range(2), range(3), range(6)))


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SIL2 header")
    magic, version, profile, count, expected, stride, flags, saved, *state = HEADER.unpack_from(data)
    if (magic, version) != (0x53494C32, 1) or profile not in PROFILES:
        raise ValueError("Invalid SIL2 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SIL2"):
        raise ValueError("Invalid SIL2 mailbox")
    if expected != len(CELLS) or count > expected or stride != ROW.size or HEADER.size + count * stride != len(data):
        raise ValueError("Invalid SIL2 row count or stride")
    target = TARGETS[(profile - PROFILES.start) // 2]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = sce.decode_witness(w, index)
        ordinal = expected - 1 - index if profile & 1 else index
        redirect, older, slot, distance, direction, action, phase = CELLS[ordinal]
        if (w[45], row["target"], row["phase"], row["mode"]) != (ordinal, target, phase, sce.NOP):
            raise ValueError(f"SIL2 visit {index} differs from its schedule")
        row.update(ordinal=ordinal, redirect=redirect, older=older, slot=slot, distance=distance, direction=direction,
                   action=action, instruction=w[46:49], mirror=w[49:52], older_word=w[52], tap=w[53], footprint=w[54])
        rows.append(row)
    return dict(profile=profile, target=target, count=count, expected=expected, flags=flags, saved=saved, mailbox=box,
                original=state[:3], restored=state[3:6], sp=state[6:8], dpc=state[8:10], rows=rows)


def tag_outcome(row):
    for flipped in (0, 1):
        if row["gpr"] == TAGS[row["direction"] ^ flipped]:
            return "new" if flipped else "old"
    return "other"


def expected_time(row):
    phase = row["phase"] % 3
    if row["target"] == sce.RAM:
        elapsed = 645 - phase + 12 * row["older"]
        tail = 69
    else:
        dmem = (575, 577, 576)[phase]
        imem = row["target"] == sce.IMEM
        elapsed = dmem + 6 * imem + (9 if imem else 3) * row["older"]
        tail = 63
    return elapsed, elapsed - tail


def check_row(row):
    if row["flags"] or row["footprint"] or not row["done"]:
        raise ValueError(f"Incomplete SIL2 visit {row['index']}, flags {row['flags']:#x}")
    if (sce.launch_phase(row["open"], row["origin"]) != row["phase"] or
            not sce.triplet(row["open"], 4) or not sce.triplet(row["close"], 3)):
        raise ValueError(f"SIL2 visit {row['index']} changed Count phase")
    elapsed, ticks, prefix, suffix = sce.independent_projection(row)
    count = sce.clocks(row["open"], 2, row["close"], 0)
    duration, tap_clocks = expected_time(row)
    tap = (tap_clocks + sce.half(row["open"])) // 2
    if (elapsed != row["elapsed"] or elapsed != count or elapsed != duration or
            sce.relative(row["tap"], row["open"][2]) != tap or
            suffix != 107 or not 0 < prefix <= 700 or not 0 < ticks <= 2048):
        raise ValueError(f"SIL2 visit {row['index']} has inconsistent Count and DPC closure")
    before, after = row["bank"]
    if (sce.relative(after, before) > 96 or sce.relative(row["open"][2], after) < 384 or
            sce.relative(row["open"][2], before) > 512 or row["ri"][0] & 0x30000 != 0x30000 or
            row["ri"][0] != row["ri"][1] or row["vi"] or row["prime"] != sce.PRIME_WORD):
        raise ValueError(f"SIL2 visit {row['index']} crossed the quiet RI interval")
    outcome = tag_outcome(row)
    replacement = row["action"] == PREINSTALLED or (row["action"] == PATCH and row["distance"] > 2)
    if (row["early"] != sce.LEDGER_SENTINEL or row["marker"] != 0x54BC or row["late"] != row["gpr"] or
            row["copy"] != MARKER or outcome != ("new" if replacement else "old")):
        raise ValueError(f"SIL2 visit {row['index']} executed the wrong path or tag")
    tag = row["slot"] + row["distance"] + 10 * row["redirect"]
    patch = row["action"] == PATCH
    new = TAG_OPCODE | TAGS[row["direction"] ^ 1]
    final = new if row["action"] != DISJOINT else TAG_OPCODE | TAGS[row["direction"]]
    prior = (0xACA40000 | (4 * tag + (0 if patch else 0x180))) if tag - 1 == row["slot"] else 0
    data = (mirror_word(tag - 1), mirror_word(tag) if patch else new, mirror_word(tag + 1))
    older = sce.PRIME_WORD if row["older"] else mirror_word(28)
    if row["instruction"] != (prior, final, 0) or row["mirror"] != data or row["older_word"] != older:
        raise ValueError(f"SIL2 visit {row['index']} changed a guard or the wrong destination")


def summarize(packet, check):
    if check and (packet["flags"] or not packet["saved"] or packet["count"] != packet["expected"] or
                  packet["sp"][0] != packet["sp"][1] or packet["dpc"][0] != packet["dpc"][1] or
                  packet["original"][1] != packet["restored"][1] or
                  (packet["original"][2] ^ packet["restored"][2]) & 0x8000 or
                  packet["mailbox"] and not passing_result(packet["mailbox"])):
        raise ValueError(f"SIL2 fixture or guest verdict failed, flags {packet['flags']:#x}")
    cells = defaultdict(Counter)
    for row in packet["rows"]:
        if check:
            check_row(row)
        key = row["redirect"], row["older"], row["slot"], row["distance"], row["action"]
        cells[key][tag_outcome(row)] += 1
    return [dict(redirect=redirect, older=older, slot=slot, distance=distance, action=action, tags=tags)
            for (redirect, older, slot, distance, action), tags in sorted(cells.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    out = {}
    try:
        for path in args.packets:
            packet = decode(path.read_bytes())
            packet["outcomes"] = summarize(packet, args.check)
            if not args.rows:
                del packet["rows"]
            out[str(path)] = packet
    except (ValueError, OSError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(out, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
