#!/usr/bin/env python3
"""Decode BBR1 vertical preload origin sweeps and signed closed-fetch pairs."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, add_first_high, count_delta
from scope_mailbox import decode as decode_mailbox

HEADER, ROW = Struct(">22I"), Struct(">50I")
FIRST_EDGE = Struct(">30I")
OFFSETS = (-64, -32, 0, 32, 64)
PLACES = ("center-page", "adjacent-page")
MODES = ("vertical-on", "vertical-empty")
LINES = (142, 144)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated BBR1 preload header")
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, load_pc, control, pitch,
     scale_x, scale_y, center_page, base_origin, center, adjacent, park1, park2, active, empty) = HEADER.unpack_from(data)
    if ((magic, stride, load_pc, pitch, base_origin) != (0x42425231, ROW.size, 0x801ea27c, 640, 0x628080)
            or version not in (6, 7) or (version == 7 and profile != 0)):
        raise ValueError("unexpected BBR1 preload layout")
    if profile not in (0, 13, 14) or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2840, profile, 0):
        raise ValueError("wrong BBR1 preload selection")
    cells = list(product(LINES, OFFSETS, (active, empty), (0, 3), (0, 4)))
    visits = [(visit, *cell) for visit in ((1, 0) if profile == 14 else (0, 1))
              for cell in (reversed(cells) if visit else cells)]
    if profile == 0:
        visits = [(0, LINES[0], offset, active, 0, 0) for offset in (-32, 0)]
    row_end = HEADER.size + count * stride
    edge_bytes = count * FIRST_EDGE.size if version == 7 and count == expected else 0
    if expected != len(visits) or count > expected or len(data) != row_end + edge_bytes:
        raise ValueError("incorrect BBR1 preload packet size")
    rows = []
    fields = (*LIVE, *RESULT, "prefix", "mode", "close0", "close1", "close2", "cycles", "pre_age",
              "scanout", "vertical", "line")
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:row_end])):
        row = dict(zip(fields, words[16:], strict=True))
        offset = row["scanout"] - base_origin + pitch * ((row["line"] - LINES[0]) // 2)
        if (row["visit"], row["line"], offset, row["vertical"], row["phase"], row["arm"]) != visits[index]:
            raise ValueError(f"unexpected BBR1 preload arm at row {index}")
        place = row["arm"] // 4
        row.update(index=index, offset=offset, placement=PLACES[place], load=(center, adjacent)[place],
                   previous=center_page + offset, mode=MODES[row["vertical"] == empty],
                   before=dict(zip(EDGE, words[:8], strict=True)), after=dict(zip(EDGE, words[8:16], strict=True)),
                   opening=[count_delta(row["open2"], row[k]) for k in ("beam_hi", "beam_lo")])
        if edge_bytes:
            edge = FIRST_EDGE.unpack_from(data, row_end + index * FIRST_EDGE.size)
            age, current_lo, current_hi, clear, rise = edge[:5]
            row.update(cause_age=age, current_lo=current_lo, current_hi=current_hi, cause_clear=clear, cause_rise=rise,
                       high_stamp=edge[5:7], previous_stamp=edge[7:9], cause_train=edge[9:])
            if not row["flags"]:
                row["opening_half"] = count_delta(row["open1"], row["open0"]) - 1
                row["actual_phase"] = 2 * (count_delta(row["open2"], origin) % 3) + row["opening_half"]
                add_first_high(row)
        rows.append(row)
    return dict(id=2840, version=version, profile=profile, count=count, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, load_pc=load_pc, control=control, pitch=pitch,
                scale_x=scale_x, scale_y=scale_y, center_page=center_page, base_origin=base_origin,
                loads=dict(zip(PLACES, (center, adjacent), strict=True)), park=[park1, park2],
                windows=dict(zip(MODES, (active, empty), strict=True)), mailbox=mailbox, samples=rows)


def contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        if not row["flags"] and row["loads"]:
            key = tuple(row[k] for k in ("visit", "line", "offset", "phase"))
            groups[key][row["mode"], row["placement"]] = row
    for (visit, line, offset, phase), cells in sorted(groups.items()):
        if len(cells) != len(MODES) * len(PLACES):
            continue
        rows = [cells[key] for key in product(MODES, PLACES)]
        ri = [len({row[edge]["ri"] & ~0x10000 for row in rows}) == 1 for edge in ("before", "after")]
        age = [max(row["opening"][0] for row in rows), min(row["opening"][1] for row in rows)]
        active_center, active_adjacent, empty_center, empty_adjacent = (row["cycles"] for row in rows)
        yield dict(visit=visit, line=line, offset=offset, phase=phase, opening=age,
                   matched=age[0] <= age[1] and all(ri), rows=[row["index"] for row in rows],
                   active=[active_center, active_adjacent], empty=[empty_center, empty_adjacent],
                   center_delta=active_center - empty_center, adjacent_delta=active_adjacent - empty_adjacent)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["contrasts"] = list(contrasts(p["samples"]))
        print(json.dumps(p))
        box = p["mailbox"]
        if args.check and (p["flags"] or p["count"] != p["expected"] or
                           len(p["contrasts"]) * len(MODES) * len(PLACES) != p["expected"] or
                           any(not row["matched"] for row in p["contrasts"]) or
                           (box and not passing_result(box["result"]))):
            raise ValueError(f"BBR1 preload flags {p['flags']:#x}, completed {p['count']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
