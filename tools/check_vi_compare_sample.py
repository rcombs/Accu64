#!/usr/bin/env python3
"""Decode VCS1 and fit VI compare observation cutoffs on one field clock."""

from argparse import ArgumentParser
from collections import defaultdict
from fractions import Fraction
from hashlib import sha256
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s20I")
ROW = Struct(">32I")
MASK = 0xffffffff
ARMS = ("cause", "current", "mi", "shot")
HEAD = """version stride expected completed flags elapsed code pc anchor compare horizontal vertical leap control
mask_saved mask_live mask_restored status_live initial_mi final_mi""".split()
ROW_HEAD = """pass arm slot age flags fields before_mi before_cause after_mi after_cause after_vi ack ack_cause""".split()


def read(words):
    return dict(open=words[0], value=words[1], close=words[2])


def decode(raw):
    selector = None
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        selector = header["id"]
        if selector not in (1584, 1585) or (header["parameter"], header["status"]) != (0, 0):
            raise ValueError("Unexpected VCS1 cold selector")
    magic, *words = HEADER.unpack_from(raw)
    p = dict(zip(HEAD, words, strict=True))
    if magic != b"VCS1" or p["stride"] != ROW.size or p["version"] not in (1, 2):
        raise ValueError("Unsupported VCS1 packet")
    compact = p["version"] == 2
    if selector not in (None, 1585 if compact else 1584):
        raise ValueError("VCS1 selector and schedule disagree")
    if len(raw) != HEADER.size + p["completed"] * ROW.size or p["completed"] > p["expected"]:
        raise ValueError("Unexpected VCS1 payload length")
    fields, shots, passes = (2, 2, 1) if compact else (32, 33, 2)
    order = []
    for visit in range(passes):
        for arm in reversed(range(4)) if visit else range(4):
            count = shots if arm == 3 else fields
            for slot in reversed(range(count)) if visit else range(count):
                age = 2944 + 2 * slot * (32 if compact else 1) if arm == 3 else 2880 + slot * 5 % 32
                order.append((visit, arm, slot, age))
    if p["expected"] != len(order):
        raise ValueError("VCS1 sweep dimensions disagree")
    p.update(magic="VCS1", sha256=sha256(raw).hexdigest(), rows=[])
    field = 0
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_HEAD, words[:13], strict=True))
        if tuple(r[key] for key in ROW_HEAD[:4]) != order[i]:
            raise ValueError(f"Unexpected VCS1 arm at row {i}")
        field += r["fields"]
        r.update(index=i, field=field, anchor_old=read(words[13:16]), anchor_new=read(words[16:19]),
                 gate=words[19], last=read(words[20:23]), first=read(words[23:26]),
                 polls=words[26], positive=words[27], complete=words[28],
                 read_mask=words[29], expected=words[30], single=words[31])
        p["rows"].append(r)
    return p


def period_range(groups, slack):
    """Each group has an independent intercept and all share a slope."""
    low, high = Fraction(700000), Fraction(850000)
    for points in groups.values():
        for i, (left, lo, hi) in enumerate(points):
            for right, later_lo, later_hi in points[i + 1:]:
                d = right - left
                if not d:
                    continue
                if later_lo is not None and hi is not None:
                    low = max(low, Fraction(later_lo - hi - 2 * slack, d))
                if later_hi is not None and lo is not None:
                    high = min(high, Fraction(later_hi - lo + 2 * slack, d))
    return low, high


def switches(points, col, band):
    candidates = set(band)
    terms = [(p[0], p[col]) for p in points if p[col] is not None]
    for i, (a, x) in enumerate(terms):
        for b, y in terms[i + 1:]:
            if a == b:
                continue
            t = Fraction(y - x, b - a)
            if band[0] < t < band[1]:
                candidates.add(t)
    return candidates


def at_period(points, period, slack):
    low = [lo - period * f - slack for f, lo, _ in points if lo is not None]
    high = [hi - period * f + slack for f, _, hi in points if hi is not None]
    return max(low), min(high)


def projection(points, band, slack, field=0):
    low = min(at_period(points, p, slack)[0] + p * field for p in switches(points, 1, band))
    high = max(at_period(points, p, slack)[1] + p * field for p in switches(points, 2, band))
    return low, high


def difference(positive, negative, band, slack):
    candidates = switches(positive, 1, band) | switches(negative, 2, band)
    low = min(at_period(positive, p, slack)[0] - at_period(negative, p, slack)[1] for p in candidates)
    candidates = switches(positive, 2, band) | switches(negative, 1, band)
    high = max(at_period(positive, p, slack)[1] - at_period(negative, p, slack)[0] for p in candidates)
    return low, high


def rounded(band):
    return [floor(band[0]), ceil(band[1])]


def analyze(packet):
    rows = [r for r in packet["rows"] if r["complete"] and not r["flags"]]
    if not rows:
        return {}
    origin = rows[0]["anchor_old"]["open"]
    groups = defaultdict(list)
    durations = defaultdict(list)
    def absolute(value):
        return (value - origin) & MASK

    for r in rows:
        f = r["field"]
        arm = ARMS[r["arm"]]
        groups["anchor/aperture"].append((f, absolute(r["anchor_old"]["open"]), absolute(r["anchor_new"]["close"])))
        durations[arm].append((r["first"]["close"] - r["first"]["open"]) & MASK)
        if arm == "shot":
            for endpoint in ("open", "close"):
                value = absolute(r["first"][endpoint])
                groups[f"{arm}/{endpoint}"].append((f, None, value) if r["positive"] else (f, value, None))
        else:
            for endpoint in ("open", "close"):
                groups[f"{arm}/{endpoint}"].append((f, absolute(r["last"][endpoint]), absolute(r["first"][endpoint])))
            groups[f"{arm}/aperture"].append((f, absolute(r["last"]["open"]), absolute(r["first"]["close"])))

    complete = {k:v for k,v in groups.items() if any(x[1] is not None for x in v) and any(x[2] is not None for x in v)}
    r = dict(origin=origin, fields=rows[-1]["field"], field_skips=sum(max(0, r["fields"] - 1) for r in rows),
             used=len(rows), read_durations={arm: [min(values), max(values)] for arm, values in durations.items()})
    for slack in range(9):
        band = period_range(complete, slack)
        if band[0] <= band[1]:
            break
    else:
        r["fit_failed"] = True
        return r
    r["fit_slack"] = slack
    r["field_period"] = [float(x) for x in band]
    r["offsets_from_cause_open"] = {}
    r["offsets_from_mi_open"] = {}
    for k, points in complete.items():
        for ref, dest in (("cause/open", "offsets_from_cause_open"), ("mi/open", "offsets_from_mi_open")):
            if ref in complete and ref != k:
                r[dest][k] = rounded(difference(points, complete[ref], band, slack))

    r["shot_straddles_cause"] = []
    if "cause/aperture" in complete:
        for row in rows:
            if row["arm"] != 3:
                continue
            low, high = projection(complete["cause/aperture"], band, slack, row["field"])
            if absolute(row["first"]["open"]) <= low and absolute(row["first"]["close"]) >= high:
                r["shot_straddles_cause"].append(dict(index=row["index"], line=row["first"]["value"],
                                                       opening=absolute(row["first"]["open"]),
                                                       close=absolute(row["first"]["close"]),
                                                       cause=rounded((low, high))))
    return r


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check and (p["flags"] or p["expected"] != p["completed"] or any(r["flags"] for r in p["rows"])):
        bad = [(r["index"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise SystemExit(f"VCS1 {p['completed']}/{p['expected']} visits, flags {p['flags']:#x}, rows {bad[:20]}")
    p["analysis"] = analyze(p)
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
