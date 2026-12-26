#!/usr/bin/env python3
"""Decode VRV1 and compare the three demand intervals at matched beam apertures."""

from argparse import ArgumentParser
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s24I")
ROW = Struct(">42I")
PHASE_ROW = Struct(">49I")
META = """version stride expected completed flags elapsed code first_pc second_pc third_pc demand victim prime
scan beam h_start v_visible v_empty prime_lead start step ages scan_left scan_right""".split()
META_ROW = "visit visible gap state age flags ri_before ri_after backing".split()
FIELDS = """first second third through_second tail total first_to_second second_to_third""".split()
STATES = ("clean", "dirty", "resident")
MASK = 0xffffffff


def sub(a, b):
    return (a - b) & MASK


def edge(raw):
    return dict(lo=raw[0], hi=raw[5], samples=[list(raw[:3]), list(raw[3:])])


def decode(raw):
    selector = None
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        selector = header["id"]
        if selector not in (1582, 1583) or (header["parameter"], header["status"]) != (0, 0):
            raise ValueError("Unexpected VRV1 cold selector")
    magic, *header = HEADER.unpack_from(raw)
    p = dict(zip(META, header, strict=True))
    version = p["version"]
    row_struct = PHASE_ROW if version in (4, 5) else ROW
    if magic != b"VRV1" or version not in (1, 2, 3, 4, 5) or p["stride"] != row_struct.size:
        raise ValueError("Unsupported VRV1 packet")
    compact = version in (2, 4)
    if selector not in (None, 1583 if compact else 1582):
        raise ValueError("VRV1 selector and schedule disagree")
    if len(raw) != HEADER.size + p["completed"] * row_struct.size or p["completed"] > p["expected"]:
        raise ValueError("Unexpected VRV1 payload length")
    p.update(magic="VRV1", sha256=sha256(raw).hexdigest(), rows=[])
    states, gaps, passes = (2, 1, 1) if compact else (3, 2, 2)
    repeats = 2 if version in (3, 5) else 1
    mode_arms = p["ages"] * states * gaps
    arms = 2 * mode_arms
    if p["expected"] != passes * arms * repeats:
        raise ValueError("Unexpected VRV1 sweep dimensions")
    for i, values in enumerate(row_struct.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(META_ROW, values[:9], strict=True))
        visit, cell = divmod(i, arms * repeats)
        if visit:
            cell = arms * repeats - 1 - cell
        cell, r["repeat"] = divmod(cell, repeats)
        expected = (visit, cell // mode_arms, cell // states % gaps * 16, cell % states,
                    p["start"] + cell // (states * gaps) % p["ages"] * p["step"])
        if tuple(r[k] for k in META_ROW[:5]) != expected:
            raise ValueError(f"Unexpected VRV1 arm at row {i}")
        r.update(index=i, edge=edge(values[9:15]), after=edge(values[15:21]),
                 gate=values[21], prime=list(values[22:25]), stamps=list(values[25:31]),
                 value=list(values[31:34]), ordered=values[34], tags_before=list(values[35:38]),
                 tags_after=list(values[38:41]), ok=values[41])
        a, b, c, d, e, f = r["stamps"]
        if row_struct is PHASE_ROW and r["state"] != 2 and not r["gap"] and r["age"] in (1232, 1264):
            origin, lo, hi, clear, rise, early, middle = values[42:]
            r.update(origin=origin, phase_edge=dict(lo=lo, hi=hi, clear=clear, rise=rise),
                     opening_stamps=[early, middle, a],
                     phase=(2 * (sub(a, origin) % 3) + sub(middle, early) - 1) % 6)
        r["count"] = dict(zip(FIELDS, (sub(b, a), sub(d, c), sub(f, e), sub(d, a),
                                       sub(f, b), sub(f, a), sub(c, b), sub(e, d)), strict=True))
        p["rows"].append(r)
    return p


def intersection(*intervals):
    lo = max(v[0] for v in intervals)
    hi = min(v[1] for v in intervals)
    return (lo, hi) if lo <= hi else None


def fit_segment(rows, edge_key="edge"):
    anchors = []
    for r in rows:
        # Unwrap relative to this segment and retain the full read bracket.
        e = r[edge_key]
        origin = rows[0][edge_key]["lo"]
        anchors.append((sub(e["lo"], origin), sub(e["hi"], origin)))
    minimum, maximum = 700000, 850000
    for i, (lo, hi) in enumerate(anchors):
        for j in range(i + 1, len(anchors)):
            later_lo, later_hi = anchors[j]
            minimum = max(minimum, (later_lo - hi) / (j - i))
            maximum = min(maximum, (later_hi - lo) / (j - i))
    if minimum > maximum or len(rows) < 3:
        return anchors, None
    fitted = []
    for i in range(len(anchors)):
        lo = max(a + (i - j) * (minimum if i >= j else maximum) for j, (a, _) in enumerate(anchors))
        hi = min(b + (i - j) * (maximum if i >= j else minimum) for j, (_, b) in enumerate(anchors))
        fitted.append((floor(lo + 1e-6), ceil(hi - 1e-6)))
    return fitted, (minimum, maximum)


def fit_fields(rows):
    groups = []
    for r in rows:
        if not r["ok"]:
            continue
        if not groups or r["visible"] != groups[-1][-1]["visible"] or not (
                700000 <= sub(r["edge"]["lo"], groups[-1][-1]["edge"]["lo"]) <= 850000):
            groups.append([])
        groups[-1].append(r)
    fits = []
    for group in groups:
        anchors, period = fit_segment(group)
        _, after_period = fit_segment(group, "after")
        origin = group[0]["edge"]["lo"]
        fits.append(dict(first=group[0]["index"], last=group[-1]["index"], visible=group[0]["visible"],
                         field_count=period, after_field_count=after_period))
        for r, (lo, hi) in zip(group, anchors, strict=True):
            stamps = [r["stamps"][0], r["prime"][0], r["prime"][1], r["stamps"][2], r["stamps"][4]]
            r["raw_opening"] = [sub(stamps[0], r["edge"]["hi"]), sub(stamps[0], r["edge"]["lo"])]
            phase_edge = r.get("phase_edge")
            if phase_edge:
                r["beam_opening"] = [sub(stamps[0], origin) - hi, sub(stamps[0], origin) - lo]
                r["beam_prime_return"] = [sub(stamps[2], origin) - hi, sub(stamps[2], origin) - lo]
            for k, stamp in zip(("opening", "prime_open", "prime_return", "second_opening", "third_opening"),
                                stamps, strict=True):
                if phase_edge:
                    r[k] = [sub(stamp, phase_edge["hi"]), sub(stamp, phase_edge["lo"])]
                else:
                    stamp = sub(stamp, origin)
                    r[k] = [stamp - hi, stamp - lo]
    return fits


def compare(p):
    fits = fit_fields(p["rows"])
    eligible = defaultdict(list)
    for r in p["rows"]:
        if not r["flags"] and "opening" in r:
            eligible[r["visit"], r["visible"], r["gap"], r["state"], r["age"]].append(r)
    contrasts = defaultdict(list)

    def record(name, plus, minus):
        for rows in product(*plus, *minus):
            use_beam = any("phase_edge" not in r for r in rows)
            opening = intersection(*(r.get("beam_opening", r["opening"]) if use_beam else r["opening"]
                                     for r in rows))
            prime = intersection(*(r.get("beam_prime_return", r["prime_return"]) if use_beam else r["prime_return"]
                                   for r in rows))
            if not opening or not prime:
                continue
            positive, negative = rows[:len(plus)], rows[len(plus):]
            distances = {f: sum(r["count"][f] for r in positive) - sum(r["count"][f] for r in negative)
                         for f in FIELDS}
            same_ri = len({(r["ri_before"], r["ri_after"]) for r in rows}) == 1
            contrasts[name].append(dict(plus=[r["index"] for r in positive], minus=[r["index"] for r in negative],
                                        opening=opening, prime_return=prime, count=distances, same_ri=same_ri))

    for (visit, visible, gap, state, age), rows in eligible.items():
        def get(v, g, s):
            return eligible.get((visit, v, g, s, age), ())

        if visible:
            record("visible-minus-empty", [rows], [get(0, gap, state)])
        if state == 1:
            record("dirty-minus-clean", [rows], [get(visible, gap, 0)])
            if visible:
                record("VI-by-dirty", [rows, get(0, gap, 0)], [get(0, gap, 1), get(1, gap, 0)])
        if visible and gap:
            record("VI-by-gap", [rows, get(0, 0, state)], [get(0, gap, state), get(1, 0, state)])
    return fits, contrasts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check and (p["flags"] or p["completed"] != p["expected"] or any(r["flags"] for r in p["rows"])):
        bad = [(r["index"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise SystemExit(f"VRV1 {p['completed']}/{p['expected']} visits, flags {p['flags']:#x}, rows {bad[:20]}")
    p["fields"], p["contrasts"] = compare(p)
    p["row_flags"] = dict((hex(k), sum(r["flags"] == k for r in p["rows"]))
                          for k in sorted({r["flags"] for r in p["rows"]}))
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
