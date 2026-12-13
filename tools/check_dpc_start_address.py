#!/usr/bin/env python3
"""Decode DLA1 slot-9 DPC START, STATUS and END at the DLX1 launch."""
import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path

import check_dpc_launch_crosscheck as lx
from check_rdram_post_grant_row import difference, intersection


MAGIC = 0x444C4131
SETTLED, PRE_START = 144, 218
GATES = (SETTLED, *range(182, 195), PRE_START)
STATUS, START, END = 2, 3, 4
OBSERVERS = (lx.OBSERVERS[0], ("sp_page", "dpc_page", "rsp_status_9", "rsp_start_9", "rsp_end_9"))
COHORT = ("visit", "swap", "background", "gate", "mode")
EXPECTED = {(1, *key) for key in product(range(2), range(2), range(2), GATES, (2, 3), (STATUS, START, END))}


def decode(raw):
    report = lx.decode(raw, magic=MAGIC, observers=OBSERVERS)
    for row in report["rows"]:
        a = row["aperture"]
        row["start_from_release"] = difference(a["start"], a["release"])
        row["end_from_release"] = difference(a["end"], a["release"])
        row["prior_end"] = report["owner_end"] if row["background"] else report["owner"]
        value = row["local_value"]
        if row["observer"] == STATUS:
            row["observation"] = "valid" if value & 0x400 else "clear"
        elif row["observer"] == START:
            row["observation"] = "prior" if value == report["owner"] else "new" if value == row["follower"] else "other"
        elif row["observer"] == END:
            row["observation"] = "prior" if value == row["prior_end"] else "new" if value == row["follower"] + 8 else "other"
    return report


def functional(report):
    issues = lx.functional(report, expected=EXPECTED, local_slot=lambda row: 233 if row["gate"] == SETTLED else 9)
    for row in report["rows"]:
        observer, gate = row["observer"], row["gate"]
        observation, value = row.get("observation"), row["local_value"]
        if (observation in (None, "other") or
                (observer == STATUS and (row["local_status"] != value or gate in (SETTLED, PRE_START) and observation != "clear")) or
                (observer in (START, END) and (gate == SETTLED and observation != "new" or
                                                gate == PRE_START and observation != "prior")) or
                (observer == END and row["local_end"] != value)):
            issues.append((row["sequence"], "slot-9 value or endpoint", value, observation))
    return issues


def common_interval(intervals):
    lo = max(interval[0] for interval in intervals)
    hi = min(interval[1] for interval in intervals)
    return [lo, hi] if lo <= hi else None


def compare(report):
    grouped = defaultdict(dict)
    for row in report["rows"]:
        grouped[tuple(row[k] for k in COHORT)][row["observer"]] = row
    results = []
    for key, group in sorted(grouped.items()):
        if not {START, STATUS, END} <= group.keys():
            continue
        address, status, end = (group[observer] for observer in (START, STATUS, END))
        rows = (address, status, end)
        fields = ("release_from_beam", "read_open_from_beam", "start_from_release", "end_from_release")
        common = {field: common_interval([r[field] for r in rows]) for field in fields}
        pair = {field: intersection(address[field], status[field]) for field in fields}
        same_ri = len({r["ri_before"] for r in rows}) == 1
        realized = [r["observation"] for r in rows]
        results.append(dict(zip(COHORT, key, strict=True), rows=[r["sequence"] for r in rows],
                            observations=realized, raw=[r["local_value"] for r in rows],
                            same_ri=same_ri, address_status_same_ri=address["ri_before"] == status["ri_before"],
                            common=common, address_status_common=pair,
                            status_minus_start={f: difference(status[f], address[f]) for f in fields},
                            end_minus_start={f: difference(end[f], address[f]) for f in fields},
                            issue_order="unresolved"))
    return results


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--json", type=Path)
    args = p.parse_args()
    try:
        report = decode(args.raw.read_bytes())
    except (OSError, ValueError) as error:
        p.error(str(error))
    issues = functional(report)
    cohorts = compare(report)
    matched = [c for c in cohorts if c["same_ri"] and all(v is not None for v in c["common"].values())]
    summary = Counter(tuple(c["observations"]) for c in matched)
    print(f"DLA1 {report['completed']}/{report['count']} visits, {len(issues)} guard problems")
    print(f"{len(matched)}/{len(cohorts)} matched START/STATUS/END cohorts")
    for (start, status, end), count in sorted(summary.items()):
        print(f"  START {start}, START_VALID {status}, END {end}: {count}")
    for issue in issues[:8]:
        print(issue)
    if args.json:
        args.json.write_text(json.dumps(dict(report=report, problems=issues, comparisons=cohorts), indent=2) + "\n")
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
