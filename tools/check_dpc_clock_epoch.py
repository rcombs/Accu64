#!/usr/bin/env python3
"""Decode #2429's matched DPC clock and STATUS reads in cached and SP code."""

import argparse
import itertools
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s15I")
ROW = Struct(">43I")
PATHS = ("cached", "dmem")
ARMS = ("alu", "first", "second", "both", "status-first", "status-second")
CLOCK_SLOTS = ((), (0,), (1,), (0, 1), (), ())
COUNT_MASK = (1 << 32) - 1
CLOCK_MASK = (1 << 24) - 1


def half(taps):
    return ((taps[1] - taps[0]) & COUNT_MASK) - 1


def exact(base, index, later, endpoint=0):
    return 2 * ((later[endpoint] - base[index]) & COUNT_MASK) + half(later) - half(base)


def reference(words):
    return dict(open=words[:3], close=words[3:6], value=words[6])


def timing(row):
    before, after = row["references"]
    reference_delta = (after["value"] - before["value"]) & CLOCK_MASK
    ref_window = 2 * exact(before["open"], 2, before["close"])
    row["reference_residual_half_clocks"] = 3 * reference_delta - 2 * exact(before["open"], 2, after["open"], 2)
    row["count_intervals"] = []
    for start, end in zip(row["counts"][1:], row["counts"][2:]):
        delta = 2 * ((end - start) & COUNT_MASK)
        row["count_intervals"].append([delta - 1, delta + 1])
    if row["arm"] == "both":
        row["clock_ticks_between_reads"] = (row["values"][1] - row["values"][0]) & CLOCK_MASK
    row["samples"] = []
    for slot in CLOCK_SLOTS[ARMS.index(row["arm"])]:
        # An interior MFC0 gives a one-clock bracket. Keep the cached
        # clock's sample offset as a shared origin for pairs of reads.
        start, end = row["counts"][slot + 1:slot + 3]
        ref_count = before["open"][2]
        lo = 4 * ((start - ref_count) & COUNT_MASK) - 2 * half(before["open"])
        hi = 4 * ((end - ref_count) & COUNT_MASK) - 2 * half(before["open"])
        tick = 3 * ((row["values"][slot] - before["value"]) & CLOCK_MASK)
        window = [max(lo, tick - 2), min(hi + 2, tick + ref_window + 2)]
        row["samples"].append(dict(slot=slot, count_interval_half_clocks=[lo, hi + 2],
                                   sample_interval_half_clocks=window,
                                   launch_projection_half_clocks=tick - 2 * exact(before["open"], 2, row["open"], 2),
                                   return_projection_half_clocks=tick - 2 * exact(before["open"], 2, row["close"]),
                                   opening_projection_half_clocks=[tick - lo - 2, tick - lo],
                                   closing_projection_half_clocks=[tick - hi - 2, tick - hi]))


def compare(rows):
    by_key = {(r["visit"], r["path"], r["store"], r["phase"], r["arm"]): r for r in rows if "samples" in r}
    for key, r in by_key.items():
        visit, path, store, phase, arm = key
        control = by_key.get((visit, path, store, phase, "alu"))
        if control:
            r["extra_clocks"] = r["clocks"] - control["clocks"]
            r["extra_count_intervals"] = [[a[0] - b[1], a[1] - b[0]]
                                          for a, b in zip(r["count_intervals"], control["count_intervals"], strict=True)]
        if arm == "both":
            for single, field in (("first", "add_second_clocks"), ("second", "add_first_clocks")):
                baseline = by_key.get((visit, path, store, phase, single))
                if baseline:
                    r[field] = r["clocks"] - baseline["clocks"]
        without_store = by_key.get((visit, path, False, phase, arm))
        if store and without_store:
            for sample, prior in zip(r["samples"], without_store["samples"], strict=True):
                for edge in ("launch", "return"):
                    field = f"{edge}_projection_half_clocks"
                    sample[f"store_shift_at_{edge}_half_clocks"] = sample[field] - prior[field]
                for edge in ("opening", "closing"):
                    field = f"{edge}_projection_half_clocks"
                    left, right = sample[field], prior[field]
                    sample[f"store_shift_at_{edge}_half_clocks"] = [left[0] - right[1], left[1] - right[0]]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2429, 0, "DCE1"):
            raise ValueError("Expected the #2429 DCE1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DCE1 header")
    fields = HEADER.unpack_from(data)
    magic, version, argument, expected, complete, flags, stride = fields[:7]
    cells = list(itertools.product(PATHS, (False, True), range(6), ARMS))
    if (magic != b"DCE1" or version != 1 or argument not in (1, 2) or
            expected != 2 * len(cells) or complete > expected or stride != ROW.size or
            len(data) != HEADER.size + complete * stride or (mailbox and mailbox["parameter"] != argument)):
        raise ValueError("Invalid DCE1 layout or selection")
    order = cells + cells[::-1] if argument == 1 else cells[::-1] + cells
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, path, store, phase, arm, bad, clocks, stored, guard, sp, status = w[:11]
        if visit != i // len(cells) or (path, store, phase, arm) != (
                PATHS.index(order[i][0]), *order[i][1:3], ARMS.index(order[i][3])):
            raise ValueError(f"Unexpected DCE1 row {i}")
        r = dict(visit=visit, path=PATHS[path], store=bool(store), phase=phase, arm=ARMS[arm],
                 flags=bad, clocks=clocks, stored=stored, guard=guard, sp=sp, status=status,
                 references=[reference(w[11:18]), reference(w[18:25])], open=w[25:28], close=w[28:31],
                 counts=w[31:35], values=w[35:37], bank_edge=w[37:39], ri=w[39:41], marker=w[41], done=w[42])
        if r["done"] and not (bad & ~16):
            timing(r)
        rows.append(r)
    compare(rows)
    return dict(version=version, argument=argument, expected=expected, complete=complete, flags=flags,
                origin=fields[7], code=fields[8], hot=fields[9], dmem=fields[10], data=fields[11],
                status=fields[12], sp=fields[13], vi=fields[14], ri=fields[15], mailbox=mailbox, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"DCE1 /{p['argument']} {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}, guest {result}")
        for r in p["rows"]:
            print(r["visit"], r["path"], r["store"], r["phase"], r["arm"], r["clocks"], r.get("extra_clocks"), r["flags"])
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check and (p["flags"] or p["complete"] != p["expected"] or any(r["flags"] or not r["done"] for r in p["rows"])
                           or not result or result[0] not in (3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("DCE1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
