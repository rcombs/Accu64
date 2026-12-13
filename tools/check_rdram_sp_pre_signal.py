#!/usr/bin/env python3
"""Decode PSG1 and bound the original RSP SIG0 separately from BUSY and data."""

import argparse
from collections import Counter
import json
from pathlib import Path

import check_rdram_dpc_ready as ready
from check_rdram_dpc_publication import OLD, TAG
from check_rdram_post_grant_row import difference
from check_rdram_sp_eligibility import compatible, SIG0, SIG1, SIG2, SIG3, BUSY

SHARED, LOCAL, SHAM, DMEM, DRY, COMPACT, EARLY = 1, 4, 8, 16, 32, 64, 128
COHORT = ("visit", "swap", "placement", "clients", "gate", "observer_mode")


def decode(raw):
    report = ready.decode(raw, pre_signal=True)
    for row in report["rows"]:
        selected, observed = row["reserved"], row["tap_value"]
        row["compact"] = bool(selected & COMPACT)
        row["dry"] = bool(selected & DRY)
        if selected & SHAM:
            row["observer_mode"] = "sham"
        elif selected & DMEM:
            row["observer_mode"] = "cpu-data"
            row["data"] = "old" if observed == OLD else "new"
        else:
            row["observer_mode"] = ("local-slot-13" if selected & LOCAL else "dry-status" if row["dry"]
                                    else "status" if row["compact"] else "status-sync")
            row["sig0"] = bool(observed & SIG0)
            row["sig1"] = bool(observed & SIG1)
            row["busy"] = bool(observed & BUSY)
            if row["dry"]:
                row["terminal_signal"] = bool(observed & SIG3)
            row["sig0_only"] = (not selected & LOCAL and row["sig0"] and not observed & (SIG1 | BUSY | 8)
                                and not row.get("terminal_signal"))
            if selected & LOCAL:
                row["data"] = "old" if row["local_value"] == OLD else "new"
                row["local_read_window"] = ("after" if observed & SIG2 else "inside" if observed & SIG3 else "before")
                row["busy_with_old_local"] = (row["busy"] and row["data"] == "old"
                                              and row["local_read_window"] == "inside")
        stamps = row["aperture"]
        row["tap_from_release"] = difference(stamps["tap"], stamps["release"])
        row["tap_from_end"] = difference(stamps["tap"], stamps["end"]) if row["clients"] in ("sp_dp", "dp_only") else None
    return report


def functional(report):
    issues = ready.functional(report)
    keys = set()
    for row in report["rows"]:
        mode = row["observer_mode"]
        sequence, selected = row["sequence"], row["reserved"]
        key = tuple(row[name] for name in (*COHORT, "cut"))
        if key in keys:
            issues.append((sequence, "duplicate key"))
        keys.add(key)
        if ((selected & (SHAM | DMEM | DRY | LOCAL)).bit_count() > 1 or selected & EARLY and not selected & LOCAL
                or row["dry"] != (row["clients"] in ("dp_only", "neither")) or row["delay"] != 36):
            issues.append((sequence, "observer selection or delay"))
        if mode == "sham" and row["tap_value"]:
            issues.append((sequence, "register-only marker"))
        if mode in ("cpu-data", "local-slot-13"):
            word = row["tap_value"] if mode == "cpu-data" else row["local_value"]
            if word not in (OLD, TAG | row["swap"]):
                issues.append((sequence, "old or new tag"))
    return issues


def signal_edges(rows):
    by_mode = {
        "status": ("sig0", "sig1", "busy"),
        "status-sync": ("sig0", "sig1", "busy"),
        "dry-status": ("sig0", "sig1", "terminal_signal"),
        "cpu-data": ("data",),
    }
    measurements = [row for row in rows if row["observer_mode"] in by_mode]
    edges = []
    for key, group in sorted(ready.group(measurements, COHORT).items()):
        for signal in by_mode[key[-1]]:
            candidates = []
            asserted = "new" if signal == "data" else True
            for negative in group:
                for positive in group:
                    if (negative[signal] == asserted or positive[signal] != asserted
                            or negative["cut"] >= positive["cut"]):
                        continue
                    if not phase_compatible(negative, positive):
                        continue
                    a, b = negative["aperture"], positive["aperture"]
                    bracket = [a["tap"][0], b["tap"][1]]
                    if bracket[0] > bracket[1]:
                        continue
                    release = [min(a["release"][0], b["release"][0]), max(a["release"][1], b["release"][1])]
                    candidates.append(dict(epoch=bracket, from_release=difference(bracket, release),
                                           width=bracket[1] - bracket[0], cuts=[negative["cut"], positive["cut"]],
                                           sequences=[negative["sequence"], positive["sequence"]],
                                           same_ri=negative["ri_before"] == positive["ri_before"],
                                           first_positive_bare=signal == "sig0" and positive["sig0_only"]))
            edges.append(dict(zip(COHORT, key, strict=True), edge=signal, closest=closest(candidates),
                              same_ri=closest([row for row in candidates if row["same_ri"]]),
                              bare_sig0=closest([row for row in candidates if row["first_positive_bare"]])))
    return edges


def phase_compatible(a, b):
    if not compatible(a, b):
        return False
    return a["clients"] != "dp_only" or all(ready.meet(a, b, "start", "end").values())


def closest(choices):
    return min(choices, key=lambda match: (match["width"], match["epoch"], match["sequences"]), default=None)


def compare(actual, reference):
    by_key = {tuple(row[name] for name in (*COHORT, "cut")): row for row in reference["rows"]}
    results = []
    for row in actual["rows"]:
        key = tuple(row[name] for name in (*COHORT, "cut"))
        ref = by_key.get(key)
        if ref is None:
            continue
        overlaps = ready.meet(row, ref, "release", "beam", "tap")
        end = ready.meet(row, ref, "start", "end") if row["clients"] in ("sp_dp", "dp_only") else {}
        results.append(dict(key=key, sequences=[row["sequence"], ref["sequence"]], overlap=overlaps | end,
                            matched=all((overlaps | end).values()) and phase_compatible(row, ref),
                            same_ri=row["ri_before"] == ref["ri_before"],
                            tap_minus_reference=difference(row["tap_from_release"], ref["tap_from_release"]),
                            sig0=[row.get("sig0"), ref.get("sig0")],
                            busy=[row.get("busy"), ref.get("busy")], data=[row.get("data"), ref.get("data")]))
    return dict(reference=reference["sha256"], visits=results)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    checks = functional(report)
    comparisons = [compare(report, decode(path.read_bytes())) for path in args.reference]
    if args.json:
        args.json.write_text(json.dumps(dict(report=report, edges=signal_edges(report["rows"]), issues=checks,
                                            comparisons=comparisons), indent=2) + "\n")
    print(f"PSG1 {report['completed']}/{report['count']} visits, {len(checks)} guard problems")
    print("bare SIG0 by background", Counter(row["clients"] for row in report["rows"] if row.get("sig0_only")))
    print("BUSY and old local word", Counter(row["clients"] for row in report["rows"] if row.get("busy_with_old_local")))
    for issue in checks[:8]:
        print(issue)
    return bool(checks)


if __name__ == "__main__":
    raise SystemExit(main())
