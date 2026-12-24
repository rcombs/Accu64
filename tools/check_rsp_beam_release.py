#!/usr/bin/env python3
"""Decode BBR1 parked-SP CPU load prefixes and phase-matched bank contrasts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, count_delta
from check_rsp_beam_preload import decode as decode_preload
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">18I")
ROWS = (Struct(">46I"), Struct(">47I"))
MODES = ("visible", "fetch-closed")
PLACES = ("same-bank", "other-bank")
COMPACT = (1, 24)


def schedule(profile, version):
    if version == 5:
        for mode in (1, 2):
            for prefix, arm in ((1, 0), (24, 0), (24, 4)):
                yield (0, mode, 0, prefix, 256, arm)
        return
    cuts = [(n, 256) for n in (range(1, 37) if profile else COMPACT)]
    if profile and version == 2:
        cuts += [(n, age) for age in (240, 272, 288, 304) for n in range(1, 4)]
    cells = list(product((1, 2), (0, 3) if profile else (0,), cuts, (0, 4)))
    for visit in (1, 0) if profile == 8 else (0, 1) if profile else (0,):
        yield from ((visit, mode, phase, n, age, arm)
                    for mode, phase, (n, age), arm in (reversed(cells) if visit else cells))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"]) not in ((2840, 7), (2840, 8), (2869, 0)) or mailbox["status"]:
            raise ValueError("expected a BBR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated BBR1 header")
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, line, load_pc,
     scanout, control, vertical, horizontal, gap, same, other) = HEADER.unpack_from(data)
    if (magic != 0x42425231 or version not in (1, 2, 5) or (line, gap) != (142, 1)
            or profile not in (0, 7, 8) or (version == 5 and profile)):
        raise ValueError("unexpected BBR1 layout")
    row_format = ROWS[version != 1]
    visits = list(schedule(profile, version))
    row_end = HEADER.size + count * stride
    if (stride != row_format.size or expected != len(visits) or count > expected
            or len(data) < row_end or (version != 5 and len(data) != row_end)
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect BBR1 schedule size")
    samples = []
    for index, words in enumerate(row_format.iter_unpack(data[HEADER.size:row_end])):
        before = dict(zip(EDGE, words[:len(EDGE)], strict=True))
        after = dict(zip(EDGE, words[len(EDGE):2 * len(EDGE)], strict=True))
        fields = (*LIVE, *RESULT, "prefix", "mode", "close0", "close1", "close2", "cycles")
        if version != 1:
            fields += ("pre_age",)
        row = dict(zip(fields, words[2 * len(EDGE):], strict=True))
        row.setdefault("pre_age", 256)
        if tuple(row[k] for k in ("visit", "mode", "phase", "prefix", "pre_age", "arm")) != visits[index]:
            raise ValueError(f"unexpected BBR1 arm at row {index}")
        row.update(index=index, before=before, after=after, mode=MODES[row["mode"] - 1],
                   placement=PLACES[row["arm"] // 4])
        if row["loads"]:
            row["open_age"] = [count_delta(row["open2"], row[k]) for k in ("beam_hi", "beam_lo")]
            row["close_age"] = [age + row["elapsed"] for age in row["open_age"]]
        if version != 1 and row["cycles"]:
            row["opening_half"] = count_delta(row["open1"], row["open0"]) - 1
            row["closing_half"] = count_delta(row["close1"], row["close0"]) - 1
        samples.append(row)
    preload = decode_preload(data[row_end:]) if version == 5 and len(data) > row_end else None
    if version == 5 and not flags and (preload is None or preload["profile"] != 0 or preload["flags"]
                                      or preload["count"] != preload["expected"] or preload["origin"] != origin):
        raise ValueError("missing or invalid compact preload packet")
    return dict(magic="BBR1", version=version, profile=profile, count=count, expected=expected, flags=flags, elapsed=elapsed,
                origin=origin, line=line, load_pc=load_pc, scanout=scanout, control=control, vertical=vertical,
                horizontal=dict(zip(MODES, (horizontal, 0), strict=True)), gap=gap,
                rings=dict(zip(PLACES, (same, other), strict=True)), mailbox=mailbox, samples=samples, preload=preload)


def contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        if row["loads"] and row["cycles"]:
            groups[row["visit"], row["phase"], row["pre_age"], row["prefix"]][row["mode"], row["placement"]] = row
    for (visit, phase, pre_age, prefix), cells in sorted(groups.items()):
        if len(cells) != len(MODES) * len(PLACES):
            continue
        rows = [cells[cell] for cell in product(MODES, PLACES)]
        vs, vo, cs, co = rows
        same_config = all(len({row[edge]["ri"] & ~0x10000 for row in rows}) == 1 for edge in ("before", "after"))
        opening = [max(row["open_age"][0] for row in rows), min(row["open_age"][1] for row in rows)]
        visible = vs["cycles"] - vo["cycles"]
        closed = cs["cycles"] - co["cycles"]
        yield dict(visit=visit, phase=phase, pre_age=pre_age, prefix=prefix, matched=same_config and opening[0] <= opening[1],
                   opening=opening, rows=[row["index"] for row in rows], visible=visible, closed=closed,
                   same_ri_bank=[len({row[edge]["ri"] & 0x10000 for row in rows}) == 1
                                 for edge in ("before", "after")],
                   bank_interaction=visible - closed,
                   same_bank_open_minus_closed=vs["cycles"] - cs["cycles"],
                   other_bank_open_minus_closed=vo["cycles"] - co["cycles"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet["samples"]))
        print(json.dumps(packet))
        mailbox = packet["mailbox"]
        if args.check and (packet["flags"] or packet["count"] != packet["expected"]
                           or (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError(f"BBR1 flags {packet['flags']:#x}, completed {packet['count']}/{packet['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
