#!/usr/bin/env python3
"""Decode BBR1 v4 CPU read cadence and report phase-matched VI excess clocks."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, count_delta
from check_rsp_beam_release import MODES
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">24I")
ROW = Struct(">47I")
PLACES = ("shared-row", "same-bank", "other-bank")
PREFIXES = (1, 2, 6, 7, 11, 12, 16, 17, 19, 20, 21, 22, 35, 36)
GAPS = range(4)
PHASES = (0, 3)


def schedule(profile):
    cells = list(product((1, 2), PHASES, PREFIXES, GAPS, (0, 4, 8)))
    for visit in ((0, 1) if profile == 11 else (1, 0)):
        for cell in (reversed(cells) if visit else cells):
            yield (visit, *cell)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2840 or mailbox["status"]:
            raise ValueError("expected a completed #2840 cadence mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated BBR1 cadence header")
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, line, load_pc,
     control, vertical, horizontal, pitch, scale_x, scale_y, scanout, *addresses) = HEADER.unpack_from(data)
    if (magic, version, stride, line) != (0x42425231, 4, ROW.size, 142) or profile not in (11, 12):
        raise ValueError("unexpected BBR1 cadence layout")
    visits = list(schedule(profile))
    if (expected != len(visits) or count > expected or len(data) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect BBR1 cadence size")
    samples = []
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        before = dict(zip(EDGE, words[:len(EDGE)], strict=True))
        after = dict(zip(EDGE, words[len(EDGE):2 * len(EDGE)], strict=True))
        fields = (*LIVE, *RESULT, "prefix", "mode", "close0", "close1", "close2", "cycles", "pre_age")
        row = dict(zip(fields, words[2 * len(EDGE):], strict=True))
        if tuple(row[k] for k in ("visit", "mode", "phase", "prefix", "spacing", "arm")) != visits[index]:
            raise ValueError(f"unexpected BBR1 cadence arm at row {index}")
        row.update(index=index, before=before, after=after, mode=MODES[row["mode"] - 1],
                   placement=PLACES[row["arm"] // 4])
        if row["loads"] and row["cycles"]:
            half = count_delta(row["open1"], row["open0"]) - 1
            young = count_delta(row["open2"], row["beam_hi"])
            old = count_delta(row["open2"], row["beam_lo"])
            # Beam reads only carry Count. Keep the full uncertainty of
            # their half ticks as well as the opening's measured half.
            row["opening_cpu"] = [2 * young + half - 1, 2 * old + half]
            row["opening_half"] = half
            row["closing_half"] = count_delta(row["close1"], row["close0"]) - 1
        samples.append(row)
    return dict(magic="BBR1", version=version, profile=profile, count=count, expected=expected,
                flags=flags, elapsed=elapsed, origin=origin, line=line, load_pc=load_pc, control=control,
                vertical=vertical, horizontal=dict(zip(MODES, (horizontal, 0), strict=True)),
                pitch=pitch, scale_x=scale_x, scale_y=scale_y, scanout=scanout, taps=addresses[:3],
                rings=dict(zip(PLACES, addresses[3:], strict=True)), mailbox=mailbox, samples=samples)


def contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        if not row["flags"] and "opening_cpu" in row:
            groups[row["visit"], row["phase"], row["prefix"], row["spacing"]][row["mode"], row["placement"]] = row
    for (visit, phase, prefix, gap), cells in sorted(groups.items()):
        if len(cells) != len(MODES) * len(PLACES):
            continue
        rows = [cells[cell] for cell in product(MODES, PLACES)]
        opening = [max(row["opening_cpu"][0] for row in rows), min(row["opening_cpu"][1] for row in rows)]
        ri = {edge: [row[edge]["ri"] for row in rows] for edge in ("before", "after")}
        same_config = all(len({value & ~0x10000 for value in values}) == 1 for values in ri.values())
        visible = dict(zip(PLACES, (row["cycles"] for row in rows[:len(PLACES)]), strict=True))
        closed = dict(zip(PLACES, (row["cycles"] for row in rows[len(PLACES):]), strict=True))
        excess = {place: visible[place] - closed[place] for place in PLACES}
        yield dict(visit=visit, phase=phase, prefix=prefix, gap=gap,
                   matched=same_config and opening[0] <= opening[1], opening_cpu=opening, ri=ri,
                   rows=[row["index"] for row in rows], visible=visible, closed=closed, excess=excess,
                   bank_interaction=excess["same-bank"] - excess["other-bank"],
                   row_interaction=excess["same-bank"] - excess["shared-row"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["contrasts"] = list(contrasts(report["samples"]))
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"BBR1 v4 #{report['profile']:x}: {report['count']}/{report['expected']} rows, "
              f"flags {report['flags']:#x}, LW {report['load_pc']:#x}")
        print("visit phase prefix gap opening_CPU shared same other bank row")
        for cell in report["contrasts"]:
            lo, hi = cell["opening_cpu"]
            print(cell["visit"], cell["phase"], cell["prefix"], cell["gap"],
                  f"{lo}..{hi}" if cell["matched"] else "unmatched", *cell["excess"].values(),
                  cell["bank_interaction"], cell["row_interaction"])
    if args.check and (report["flags"] or report["count"] != report["expected"] or
                       any(row["flags"] for row in report["samples"]) or
                       not passing_result(report["mailbox"])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
