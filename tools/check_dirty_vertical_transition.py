#!/usr/bin/env python3
"""Decode DVT1 fixed-PC prefixes around the programmed VI vertical start."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_dcache_dirty_vertical import MASK, decode_row, intersection
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">208I")
ROW = Struct(">65I")
STARTS = (1023, 37, 196, 198, 200)
MODES = ("empty", "passing", "start-196", "start-198", "start-200")
AGES = (24, 2560)


def elapsed(start, end):
    return (end - start) & MASK


def signed(word):
    return (word ^ 0x80000000) - 0x80000000


def survey(words):
    edges = [words[i:i + 3] for i in range(0, 18, 3)]
    if not any(words):
        return None
    lo, hi, _ = edges[0]
    return dict(edges=edges, ages={line: [elapsed(hi, start), elapsed(lo, end)]
                                  for start, end, line in edges[1:]})


def relationship(row, cadence):
    limit = STARTS[row["mode"]]
    if row["mode"] < 2:
        return MODES[row["mode"]]
    if row["end_beam"] < limit:
        return "before"
    edge = cadence and cadence["ages"].get(limit)
    if edge and row["close_age"][0] > edge[1]:
        return "after-survey"
    if edge and row["close_age"][1] < edge[0]:
        return "before-survey"
    return "overlap"


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DVT1 header")
    h = HEADER.unpack_from(raw)
    (magic, version, stride, profile, complete, expected, flags, ticks,
     target, victim, origin, code, first_pc, scan_hash) = h[:14]
    if (magic, version, stride) != (0x44565431, 1, ROW.size) or profile not in (0, 2, 3):
        raise ValueError("Invalid DVT1 header")
    if complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid DVT1 packet length")
    if expected not in ((340, 420) if profile else (6,)):
        raise ValueError("Invalid DVT1 visit count")
    surveys = [survey(h[i:i + 18]) for i in range(28, len(h), 18)]
    rows = []
    seen = set()
    for sequence, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        mode, age, slot = values[:3]
        row = decode_row(sequence, values[3:])
        visit = row["visit"]
        if (mode >= len(MODES) or age >= len(AGES) or visit not in (0, 1)
                or (profile and slot >= expected // 20)
                or (not profile and (mode not in (0, 1, 3) or age or visit or slot >= 2))):
            raise ValueError("Invalid DVT1 arm")
        key = visit, mode, age, slot
        if key in seen:
            raise ValueError("Duplicate DVT1 arm")
        seen.add(key)
        if not row["flags"] and (row["vertical"] != ((STARTS[mode] << 16) | 511)
                                 or row["age"] != AGES[age] or row["kind"] != 0
                                 or row["horizontal"] or row["beam"] != 192):
            raise ValueError("Mismatched DVT1 fixture")
        row.update(mode=mode, age_index=age, slot=slot,
                   close_age=[elapsed(row[edge], row["close"]) for edge in ("edge_hi", "edge_lo")])
        pass_index = visit ^ int(profile == 3)
        cadence = surveys[5 * pass_index + mode]
        row["first_passing_relation"] = relationship(row, cadence)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), profile=profile, expected=expected, complete=complete,
                flags=flags, ticks=ticks, target=target, victim=victim, origin=origin, code=code,
                first_pc=first_pc, scan_hash=scan_hash, vi=h[14:28], surveys=surveys, rows=rows)


def comparisons(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        if not row["flags"]:
            groups[row["visit"], row["age_index"], row["prefix"]][row["mode"]] = row
    matched = []
    increments = []
    previous = {}
    for (visit, age, prefix), arms in sorted(groups.items()):
        if 0 not in arms:
            continue
        for mode, row in sorted(arms.items()):
            if mode == 0:
                continue
            empty = arms[0]
            aperture = intersection([empty, row])
            item = dict(visit=visit, age=AGES[age], lines=prefix, mode=MODES[mode],
                        aperture=aperture, phase=row["actual_phase"],
                        issue_delta=row["issue"] - empty["issue"],
                        drain_delta=row["drain"] - empty["drain"],
                        beam=[empty["end_beam"], row["end_beam"]],
                        close_age=row["close_age"], relation=row["first_passing_relation"])
            matched.append(item)
            key = visit, age, mode
            if key in previous:
                old_empty, old = previous[key]
                bounds = intersection([old_empty, old, empty, row])
                increments.append(dict(visit=visit, age=AGES[age], mode=MODES[mode],
                                       lines=[old["prefix"], prefix], aperture=bounds,
                                       relations=[old["first_passing_relation"], item["relation"]],
                                       beam=[old["end_beam"], row["end_beam"]],
                                       issue_delta=item["issue_delta"] - (old["issue"] - old_empty["issue"])))
            previous[key] = empty, row
    return matched, increments


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(row["flags"] or row["actual_phase"] is None for row in report["rows"])
            or any(row["aperture"] is None for row in report["comparisons"])):
        raise ValueError("Incomplete or failing DVT1 sample")
    if report["profile"] and any(not x or list(x["ages"]) != list(range(194, 204, 2))
                                 for x in report["surveys"]):
        raise ValueError("Incomplete DVT1 line surveys")
    if "mailbox" in report:
        info = report["mailbox"]
        kind, value, lo, hi = info["result"]
        if (info["id"], info["parameter"]) != (2455 if report["profile"] else 2527, report["profile"]):
            raise ValueError("Incorrect DVT1 selection")
        if not ((kind == 1 and value == lo == hi == 0)
                or (kind == 8 and signed(lo) <= signed(value) <= signed(hi))):
            raise ValueError("Failing DVT1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = None
        if raw.startswith(MAILBOX_MAGIC):
            info, raw = decode_mailbox(raw)
        report = decode(raw)
        if info is not None:
            report["mailbox"] = info
        report["comparisons"], report["increments"] = comparisons(report)
        if args.check:
            check(report)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
