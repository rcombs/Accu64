#!/usr/bin/env python3
"""Decode #1456 IRF2 warm/cold VI-edge and clean D-load observations."""
import argparse
import json
from pathlib import Path
import struct

from check_ifetch_refresh import ENABLE, PHASES, delta, sample, span
from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version ready failed tv completed count stride target caller data_code data_target origin width "
    "control anchor line_count scan_seed ri_initial ri_final quiet_begin quiet_end ai_control phases_count"
).split()
MODES = (
    ("I passing closed H", 0, 0x002501ff, 0x6104),
    ("I passing visible", 0x006c02ec, 0x002501ff, 0x6104),
    ("I inverted closed H", 0, 0x03ff0000, 0x6104),
    ("D passing closed H", 0, 0x002501ff, 0x01400009),
    ("D inverted closed H", 0, 0x03ff0000, 0x01400009),
)
STRIDE = 168
SIZE = 148 + 2 * len(MODES) * len(PHASES) * 2 * STRIDE
UNSET = 0xffffffff


def reading(fields):
    lo, value, hi = fields
    return dict(lo=lo, value=value, hi=hi)


def line(read):
    return read["value"] & 0x3fe


def ages(count, lo, hi):
    return [delta(count, hi), delta(count, lo)]


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1456, 1, 0):
            raise ValueError("expected a #1456 Visible and data edge mailbox")
    if len(data) != SIZE:
        raise ValueError(f"incorrect IRF2 size {len(data)}")
    h = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", data), strict=True))
    grid = struct.unpack_from(f">{len(PHASES)}i", data, len(HEADER) * 4)
    if ((h["magic"], h["version"], h["ready"], h["stride"], h["count"], h["phases_count"])
            != (0x49524632, 1, 1, STRIDE, 260, len(PHASES)) or grid != PHASES):
        raise ValueError("unsupported IRF2 header")
    rows = []
    pos = 148
    for visit in range(2):
        for mode, (name, *_) in enumerate(MODES):
            for phase in PHASES:
                for cold in range(2):
                    r = sample(data, pos)
                    next_old, next_new, sequence, previous_mode, previous_cold, hor, vert, flags = parse_tail(data, pos)
                    pos += STRIDE
                    if sequence == 0:
                        continue
                    if r is None:
                        r = {}
                    r.update(visit=visit, mode=mode, name=name, phase=phase, cold=cold,
                             next_old=next_old, next_new=next_new, sequence=sequence,
                             previous_mode=previous_mode, previous_cold=previous_cold,
                             h=hor, v=vert, flags=flags)
                    if r.get("count") is not None:
                        a, b = r["edge"]
                        r["projected_open"] = ages(r["demand"][0], a + h["line_count"], b + h["line_count"])
                        r["projected_close"] = ages(r["demand"][1], a + h["line_count"], b + h["line_count"])
                        past = r["reads"]["beam_before"], r["reads"]["beam_after"]
                        r["following_from_return"] = [delta(next_old["lo"], r["demand"][1]),
                                                       delta(next_new["hi"], r["demand"][1])]
                        r["observed_edge"] = None
                        r["observed_open"] = None
                        for pre, post in (past, (next_old, next_new)):
                            if (line(pre), line(post)) == (h["anchor"], h["anchor"] + 2):
                                r["observed_edge"] = [pre["lo"], post["hi"]]
                                r["observed_open"] = ages(r["demand"][0], pre["lo"], post["hi"])
                                break
                    rows.append(r)
    return h, rows


def parse_tail(data, pos):
    w = struct.unpack_from(">12I", data, pos + 120)
    return reading(w[:3]), reading(w[3:6]), *w[6:]


def check(h, rows):
    if h["failed"] or h["completed"] != h["count"] or len(rows) != h["count"]:
        raise ValueError(f"IRF2 flags {h['failed']:#x}, {h['completed']}/{h['count']} visits")
    if (h["target"], h["data_target"], h["origin"], h["anchor"], h["control"], h["width"]) != (
            0x80240020, 0x80240030, 0x560000, 192, 0x13016, 320):
        raise ValueError("unexpected IRF2 fixture placement")
    if (h["quiet_begin"] or h["quiet_end"] or
        not all(h[key] & ENABLE for key in ("ri_initial", "ri_final"))):
        raise ValueError("invalid device or RI state")
    previous = (UNSET, UNSET)
    for seq, r in enumerate(sorted(rows, key=lambda x: x["sequence"]), 1):
        _, hor, vert, tag = MODES[r["mode"]]
        if (r["sequence"] != seq or (r["previous_mode"], r["previous_cold"]) != previous or
            r["flags"] or (r["h"], r["v"]) != (hor, vert) or r["tag"] != tag or
            not 0 < r["count"] < 512 or not (r["ri"][0] & r["ri"][2] & ENABLE) or
            r["ri"][1] or any(r["pause"]) or
            [x & 0x3fe for x in r["edge_beam"]] != [h["anchor"] - 2, h["anchor"]] or
            line(r["next_old"]) + 2 != line(r["next_new"]) or
            not 0 < delta(r["next_new"]["hi"], r["next_old"]["lo"]) < 256 or
            any(word & 0xc0000000 for word in r["status"]) or
            any(r["reads"][k]["value"] for k in ("length_before", "length_after"))):
            raise ValueError(f"invalid IRF2 observation {seq}")
        previous = r["mode"], r["cold"]


def comparisons(rows):
    data = {(r["visit"], r["mode"], r["phase"], r["cold"]): r for r in rows if r.get("count") and not r["flags"]}
    paired = []
    for (visit, mode, phase, cold), row in data.items():
        if not cold:
            continue
        checks = [(mode, 0, "cold minus warm")]
        if mode in (1, 2, 4):
            control = 3 if mode == 4 else 0
            checks.append((control, 1, "visible minus closed H" if mode == 1 else "inverted minus passing"))
        for other_mode, other_cold, name in checks:
            other = data.get((visit, other_mode, phase, other_cold))
            if other is None:
                continue
            observed = row["observed_open"], other["observed_open"]
            paired.append(dict(visit=visit, phase=phase, mode=row["name"], label=name,
                               signed=row["count"] - other["count"],
                               shared_projection=overlap(row["projected_open"], other["projected_open"]),
                               shared_observed=overlap(*observed) if all(observed) else None))
    return paired


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("inputs", type=Path, nargs="+")
    args = parser.parse_args()
    result = []
    for path in args.inputs:
        try:
            h, rows = decode(path.read_bytes())
            if args.check:
                check(h, rows)
        except (OSError, ValueError) as exc:
            parser.error(f"{path}: {exc}")
        pairs = comparisons(rows)
        result.append(dict(path=str(path), header=h,
                           cold_by_phase={mode: {p: span(r["count"] for r in rows
                                                         if r["cold"] and r["name"] == mode and r["phase"] == p
                                                         and r.get("count")) for p in PHASES}
                                          for mode, *_ in MODES},
                           contrasts=pairs, rows=None if args.summary else rows))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
