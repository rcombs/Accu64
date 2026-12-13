#!/usr/bin/env python3
"""Decode DSA1 CPU read widths and independent RSP DRAM_ADDR marker cuts."""

import argparse
from collections import Counter
import json
from pathlib import Path

import check_rdram_dpc_ready as ready
from check_rdram_dpc_publication import OLD, TAG
from check_rdram_post_grant_row import difference
from check_rdram_sp_eligibility import (
    BUSY, COHORT, DRAM, DMEM, EARLY_LOCAL, LOCAL, SHALLOW, SHARED,
    SIG0, SIG1, SIG2, SIG3, compatible, peer_pairs,
)

DEPENDENT, DRY = SHALLOW, EARLY_LOCAL


def cursor(value, source):
    return "terminal" if value == source + 8 else "source" if value == source else "prior"


def marker(value, slot=0):
    before, after = {1: (SIG0, SIG1), 2: (SIG1, SIG3)}.get(slot, (SIG3, SIG2))
    return "after" if value & after else "inside" if value & before else "before"


def decode(raw):
    report = ready.decode(raw, cursor_aperture=True)
    for r in report["rows"]:
        detail, value, slot = r["reserved"], r["tap_value"], r["direction"]
        if slot:
            r["observe"] = "rsp_dry" if detail & DRY else "rsp_dram"
            r["state"] = marker(value, slot)
            r["rsp_slot"] = slot
            if not detail & DRY:
                r["rsp_cursor"] = cursor(r["local_value"], r["sp_source"])
        elif detail & DRAM:
            if detail & DEPENDENT:
                r["observe"] = "cpu_dry" if detail & DRY else "cpu_dependent"
            else:
                r["observe"] = "dram"
            r["state"] = "register" if r["observe"] == "cpu_dry" else cursor(value, r["sp_source"])
        elif detail & DMEM:
            r["observe"] = "dmem"
            r["state"] = "old" if value == OLD else "new"
        elif detail & LOCAL:
            r["observe"] = "local_marker_13" if detail & EARLY_LOCAL else "local_marker_25"
            r["state"] = marker(value)
            r["rsp_dmem"] = "old" if r["local_value"] == OLD else "new"
        else:
            r["observe"] = "busy"
            r["state"] = ("busy" if value & BUSY else "post_idle" if value & SIG1 else
                          "offer_marker" if value & SIG0 else "pre_idle")
        a = r["aperture"]
        r["tap_width"] = a["tap"][1] - a["tap"][0]
        r["tap_from_release"] = difference(a["tap"], a["release"])
        r["tap_from_end"] = difference(a["tap"], a["end"]) if r["clients"] == "sp_dp" else None
    return report


def functional(report):
    issues = ready.functional(report)
    cohorts = Counter()
    for r in report["rows"]:
        seq, observe, flags = r["sequence"], r["observe"], r["reserved"] & ~SHARED
        key = tuple(r[k] for k in (*COHORT, "cut")) + (r["direction"],)
        cohorts[key] += 1
        allowed = {"dram": DRAM, "cpu_dependent": DRAM | DEPENDENT, "cpu_dry": DRAM | DEPENDENT | DRY,
                   "busy": 0, "dmem": DMEM, "local_marker_13": LOCAL | EARLY_LOCAL, "local_marker_25": LOCAL,
                   "rsp_dram": LOCAL | DRAM, "rsp_dry": LOCAL | DRAM | DRY}
        if flags != allowed[observe] or r["delay"] != 36 or r["gate"] != 200 or r["kind"] != "literal":
            issues.append((seq, "selector"))
        if observe == "cpu_dry" and r["tap_value"] != 0xA4040004:
            issues.append((seq, "CPU dry result"))
        if observe == "rsp_dry" and r["local_value"]:
            issues.append((seq, "RSP dry result"))
        if observe == "dmem" and r["tap_value"] not in (OLD, TAG | r["swap"]):
            issues.append((seq, "CPU payload"))
        if observe.startswith("local_marker_") and r["local_value"] not in (OLD, TAG | r["swap"]):
            issues.append((seq, "RSP payload"))
        if r["direction"] and (r["sp_status"] & (SIG2 | SIG3)) != SIG2 | SIG3:
            issues.append((seq, "RSP marker completion"))
    if any(count != 1 for count in cohorts.values()):
        issues.append(("duplicate visit",))
    return issues


def cpu_pairs(rows):
    """Report signed widths and keep actual intersections for every scheduled pair."""
    fields = ("visit", "swap", "placement", "clients", "cut")
    observations = {"dram", "cpu_dependent", "cpu_dry"}
    result = []
    for key, group in sorted(ready.group([r for r in rows if r["observe"] in observations], fields).items()):
        trials = {r["observe"]: r for r in group}
        if not observations <= trials.keys():
            continue
        legacy, dependent, dry = (trials[k] for k in ("dram", "cpu_dependent", "cpu_dry"))
        result.append(dict(zip(fields, key, strict=True), rows=[r["sequence"] for r in (legacy, dependent, dry)],
                           widths=[r["tap_width"] for r in (legacy, dependent, dry)],
                           dependent_minus_dry=dependent["tap_width"] - dry["tap_width"],
                           dependent_minus_legacy=dependent["tap_width"] - legacy["tap_width"],
                           states=[legacy["state"], dependent["state"]],
                           same_ri=legacy["ri_before"] == dependent["ri_before"] == dry["ri_before"],
                           legacy_dependent=ready.meet(legacy, dependent, "release", "beam", "tap", "start", "end"),
                           dependent_dry=ready.meet(dependent, dry, "release", "beam", "tap", "start", "end"),
                           dependent_end_minus_legacy=difference(dependent["aperture"]["end"],
                                                                 legacy["aperture"]["end"]),
                           dependent_end_minus_dry=difference(dependent["aperture"]["end"],
                                                              dry["aperture"]["end"])))
    return result


def local_markers(rows):
    """Bracket CPU observations of the before/after RSP markers for each slot."""
    fields = (*COHORT, "rsp_slot")
    groups = ready.group([r for r in rows if r["direction"]], fields)
    result = []
    for key, group in sorted(groups.items()):
        spans = []
        for a in group:
            for b in group:
                if (a["state"] == "before" and b["state"] == "after" and a["cut"] < b["cut"]
                        and compatible(a, b)):
                    lo, hi = a["tap_from_release"][0], b["tap_from_release"][1]
                    if lo <= hi:
                        spans.append(dict(interval=[lo, hi], rows=[a["sequence"], b["sequence"]],
                                          same_ri=a["ri_before"] == b["ri_before"]))
        narrower = min(spans, key=lambda r: r["interval"][1] - r["interval"][0], default=None)
        result.append(dict(zip(fields, key, strict=True), closest=narrower,
                           sampled=dict(Counter(r["rsp_cursor"] for r in group if "rsp_cursor" in r))))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    problems = functional(report)
    if args.json:
        rows = report["rows"]
        result = dict(report=report, problems=problems, cpu_pairs=cpu_pairs(rows),
                      rsp_markers=local_markers(rows),
                      peer_pairs=peer_pairs([r for r in rows if not r["direction"]]))
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print(f"DSA1 {report['completed']}/{report['count']} visits, {len(problems)} guard problems")
    for problem in problems[:8]:
        print(problem)
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
