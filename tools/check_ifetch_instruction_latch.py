#!/usr/bin/env python3
"""Check SIL1 instruction acquisition and same-row store controls."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct
import sys

import check_ifetch_count_epoch_edge as sce
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">70I")
SCOUT_ROW = Struct(">43I2i10I")
ROW = Struct(">43I2i52I")
PROFILES = (0x180, 0x181)
PATCH, DISJOINT, PREINSTALLED = range(3)
TAGS = (0x39B5, 0xC64A)
TAG_OPCODE = 0x34020000
SCR_MARKER = 0x54BC


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SIL1 header")
    magic, version, profile, count, expected, stride, flags, saved, *state = HEADER.unpack_from(data)
    if magic != 0x53494C31 or version not in (1, 2) or profile not in PROFILES:
        raise ValueError("Invalid SIL1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SIL1"):
        raise ValueError("Invalid SIL1 mailbox")
    cells = list(product((4, 5), range(1, 6), range(2), range(3), range(6)))
    if profile == PROFILES[1]:
        cells.reverse()
    layout = SCOUT_ROW if version == 1 else ROW
    if expected != len(cells) or count > expected or stride != layout.size or HEADER.size + count * stride != len(data):
        raise ValueError("Invalid SIL1 row count or stride")
    rows = []
    for index, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        row = sce.decode_witness(w, index)
        action, direction, slot, distance = w[45:49]
        if (slot, distance, direction, action, row["phase"]) != cells[index]:
            raise ValueError(f"SIL1 visit {index} differs from the requested coordinates")
        split = 52 if version == 1 else 81
        row.update(action=action, direction=direction, slot=slot, distance=distance,
                   instruction=w[49:split], mirror=w[split:])
        rows.append(row)
    return dict(profile=profile, version=version, count=count, expected=expected, flags=flags, saved=saved, mailbox=box,
                original=state[:3], restored=state[3:6], sp=state[6:8], dpc=state[8:10], rows=rows)


def mirror_word(slot):
    return 0x46BF7A00 ^ (0x9D3B * slot)


def check_row(row, exact=False):
    if row["flags"] or not row["done"] or row["target"] != sce.RAM or row["mode"] != sce.NOP:
        raise ValueError(f"Incomplete SIL1 visit {row['index']}, flags {row['flags']:#x}")
    if (sce.launch_phase(row["open"], row["origin"]) != row["phase"] or
            not sce.triplet(row["open"], 4) or not sce.triplet(row["close"], 3)):
        raise ValueError(f"SIL1 visit {row['index']} changed Count phase")
    elapsed, ticks, prefix, suffix = sce.independent_projection(row)
    count = sce.clocks(row["open"], 2, row["close"], 0)
    if elapsed != row["elapsed"] or elapsed != count or suffix != 107 or not 0 < prefix <= 700 or not 0 < ticks <= 2048:
        raise ValueError(f"SIL1 visit {row['index']} has inconsistent Count and DPC closure")
    before, after = row["bank"]
    if (sce.relative(after, before) > 96 or sce.relative(row["open"][2], after) < 384 or
            sce.relative(row["open"][2], before) > 512 or row["ri"][0] & 0x30000 != 0x30000 or
            row["ri"][0] != row["ri"][1] or row["vi"] or row["prime"] != sce.PRIME_WORD):
        raise ValueError(f"SIL1 visit {row['index']} crossed the quiet RI interval")

    patch = row["action"] == PATCH
    old = TAGS[row["direction"]]
    new = TAGS[row["direction"] ^ 1]
    installed = new if row["action"] == PREINSTALLED else old
    index = row["slot"] + row["distance"]
    destination = 4 * index + (0 if patch else 0x180)
    image = [0] * 32
    image[:2] = 0x3C043402, 0x34840000 | new
    image[2] = 0x3402DDE1
    image[15:18] = 0x00401825, 0x34050000 | SCR_MARKER, 0x03E00008
    image[row["slot"]] = 0xACA40000 | destination
    image[index] = TAG_OPCODE | (new if patch else installed)
    mirror = [mirror_word(i) for i in range(16)]
    if not patch:
        mirror[index] = TAG_OPCODE | new
    if len(row["instruction"]) == 3:
        image, mirror = image[index - 1:index + 2], mirror[index - 1:index + 2]
    if row["instruction"] != tuple(image) or row["mirror"] != tuple(mirror):
        raise ValueError(f"SIL1 visit {row['index']} has the wrong stored word or neighbors")
    expected = (old, new) if patch else (installed,)
    if patch and exact:
        expected = (new if row["distance"] > 2 else old,)
    if (row["early"] != sce.LEDGER_SENTINEL or row["marker"] != SCR_MARKER or row["late"] != row["gpr"] or
            row["gpr"] not in expected):
        raise ValueError(f"SIL1 visit {row['index']} executed an invalid tag")
    if exact and elapsed != 645 - row["phase"] % 3:
        raise ValueError(f"SIL1 visit {row['index']} changed the fixed-length elapsed time")


def summarize(packet, check):
    if check and (packet["flags"] or not packet["saved"] or packet["count"] != packet["expected"] or
                  packet["sp"][0] != packet["sp"][1] or packet["dpc"][0] != packet["dpc"][1] or
                  packet["original"][1] != packet["restored"][1] or
                  (packet["original"][2] ^ packet["restored"][2]) & 0x8000 or
                  packet["mailbox"] and not passing_result(packet["mailbox"])):
        raise ValueError(f"SIL1 fixture or guest verdict failed, flags {packet['flags']:#x}")
    result = defaultdict(Counter)
    for row in packet["rows"]:
        if check:
            check_row(row, exact=packet["version"] == 2)
        lane = row["slot"] & 1
        outcome = "old" if row["gpr"] == TAGS[row["direction"]] else (
            "new" if row["gpr"] == TAGS[row["direction"] ^ 1] else "other")
        result[lane, row["distance"], row["action"]][outcome, row["elapsed"]] += 1
    return [dict(lane=lane, distance=distance, action=action,
                 samples=[(tag, clocks, count) for (tag, clocks), count in sorted(samples.items())])
            for (lane, distance, action), samples in sorted(result.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    result = {}
    try:
        for path in args.packets:
            packet = decode(path.read_bytes())
            packet["outcomes"] = summarize(packet, args.check)
            if not args.rows:
                del packet["rows"]
            result[str(path)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
