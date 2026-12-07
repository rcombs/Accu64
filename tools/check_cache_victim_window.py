#!/usr/bin/env python3
"""Decode reciprocal demand/return windows from the preloaded cache walker."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_cache_victim_walk import HEADER, VI_NAMES, count_delta, functional as walk_checks, read_trial, span

APERTURES = ("full", "first_demand", "second_demand", "second_return")
VIDEOS = ("closed", "visible")
STORES = ("early", "late")
VICTIMS = ("clean", "dirty")
VISITS = range(2)
AXES = (VISITS, VIDEOS, range(3), VICTIMS, STORES, APERTURES)
ROWS = tuple(product(*AXES))
ROW = struct.Struct(">36I")
SIZE = HEADER.size + len(ROWS) * ROW.size
PLACEMENT = (0x80058000, 0x80050000, 0x4c040, 0x26800)


def beam_offset(stamp, edge):
    return [count_delta(stamp, t) for t in reversed(edge["count"])]


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x43565732, 1, 1) or h[6] != 512:
        raise ValueError("Invalid cache victim window header")
    rows = {}
    for key, words in zip(ROWS, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        visit, video, misses, victim, store, aperture = key
        parent = (visit, video, "active", misses, victim, store, "alternating")
        r = read_trial(words[:32] + words[34:], parent)
        r["aperture"] = aperture
        lo, hi = words[32:34]
        r["window"] = [lo, hi]
        if aperture != "full":
            r["window_count"] = count_delta(hi, lo)
            r["opening_minus_beam"] = beam_offset(lo, r["anchor"])
            r["cut_minus_beam"] = beam_offset(hi, r["anchor"])
        rows[key] = r
    return dict(failed=h[3], tv=h[4], completed=h[5], steps=h[6], code=h[7], arena=h[8], pcm=h[9],
                scan=h[10], pcm_errors=h[11], vi=dict(zip(VI_NAMES, h[12:26], strict=True)),
                before=list(h[26:30]), after=list(h[30:34]), rows=rows)


def functional(data):
    errors = []
    if (data["code"], data["arena"], data["pcm"], data["scan"]) != PLACEMENT:
        errors.append("Unexpected preloaded fixture placement")
    if data["completed"] != len(ROWS):
        errors.append(f"Only {data['completed']}/{len(ROWS)} split-window trials completed")
    for aperture in APERTURES:
        rows = {key[:2] + ("active",) + key[2:5] + ("alternating",): r
                for key, r in data["rows"].items() if key[-1] == aperture}
        errors += [f"{aperture}: {s}" for s in walk_checks(dict(data, rows=rows, completed=len(rows)),
                                                          expected_rows=len(rows))]
        for key, r in rows.items():
            lo, hi = r["window"]
            if aperture == "full":
                if lo or hi:
                    errors.append(f"{key}: uninstrumented control has internal stamps")
            elif not (count_delta(lo, r["start"]) >= 0 and r["window_count"] > 0
                      and count_delta(r["end"], hi) >= 0):
                errors.append(f"{key}: split stamp outside its outer Count interval")
    return errors


def contrasts(data):
    rows = data["rows"]
    result = []
    for visit, video, store in product(VISITS, VIDEOS, STORES):
        dirty = {}
        for misses in range(3):
            values = {}
            for aperture in APERTURES:
                clean, changed = [rows[(visit, video, misses, state, store, aperture)] for state in VICTIMS]
                field = "count" if aperture == "full" else "window_count"
                values[aperture] = changed[field] - clean[field]
            dirty[misses] = values
        effect = {aperture: dirty[2][aperture] - dirty[1][aperture] for aperture in APERTURES}
        effect["walker_1_service"] = effect["second_demand"] - effect["first_demand"]
        effect["walker_2_service"] = effect["second_return"] - effect["second_demand"]
        result.append(dict(visit=visit, video=video, store=store, dirty_minus_clean=dirty,
                           second_walker_effect=effect))
    return result


def summarize(data):
    pairs = contrasts(data)
    return [dict(video=video, store=store, ranges={
        name: span(row["second_walker_effect"][name] for row in pairs
                   if (row["video"], row["store"]) == (video, store))
        for name in (*APERTURES, "walker_1_service", "walker_2_service")})
        for video, store in product(VIDEOS, STORES)]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--summary", action="store_true")
    cli.add_argument("--check", action="store_true", help="check setup, endpoints, guards and publication")
    args = cli.parse_args()
    try:
        d = decode(args.packet.read_bytes())
        errors = functional(d)
        if args.check and errors:
            raise ValueError("\n".join(errors))
        out = dict(issues=errors, summary=summarize(d), contrasts=contrasts(d))
        if not args.summary:
            out["raw"] = dict(d, rows=list(d["rows"].values()))
        print(json.dumps(out, indent=2))
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
