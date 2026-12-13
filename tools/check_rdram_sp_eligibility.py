#!/usr/bin/env python3
"""Decode DSV5 and bracket each observable RSP release/DMA transition."""

import argparse
from collections import Counter
import json
from pathlib import Path

import check_rdram_dpc_ready as ready
from check_rdram_dpc_publication import OLD, TAG
from check_rdram_post_grant_row import difference

SHARED, LOCAL, DRAM, DMEM, SIGNAL, SHALLOW, EARLY_LOCAL = (1, 4, 8, 16, 32, 64, 128)
SIG0, SIG1, SIG2, SIG3, BUSY = (0x80, 0x100, 0x200, 0x400, 4)
COHORT = ("visit", "swap", "placement", "clients", "observe", "delay")


def decode(raw):
    report = ready.decode(raw, eligibility=True)
    for r in report["rows"]:
        flags, value = r["reserved"], r["tap_value"]
        if flags & DRAM:
            r["observe"] = "dram"
            r["state"] = ("terminal" if value == r["sp_source"] + 8 else
                          "source" if value == r["sp_source"] else "prior")
        elif flags & DMEM:
            r["observe"] = "dmem"
            r["state"] = "old" if value == OLD else "new"
        elif flags & SIGNAL:
            r["observe"] = "terminal_signal"
            r["state"] = "set" if value & SIG3 else "clear"
        elif flags & LOCAL:
            r["observe"] = "local_marker_13" if flags & EARLY_LOCAL else "local_marker_25"
            r["state"] = "after" if value & SIG2 else "inside" if value & SIG3 else "before"
            r["rsp_dmem"] = "old" if r["local_value"] == OLD else "new"
        else:
            r["observe"] = "busy"
            r["state"] = ("busy" if value & BUSY else "post_idle" if value & SIG1 else
                          "offer_marker" if value & SIG0 else "pre_idle")
        a = r["aperture"]
        r["tap_from_release"] = difference(a["tap"], a["release"])
        r["tap_from_end"] = difference(a["tap"], a["end"]) if r["clients"] == "sp_dp" else None
    return report


def functional(d):
    issues = ready.functional(d)
    for r in d["rows"]:
        detail, value = r["reserved"], r["tap_value"]
        identity = detail & (LOCAL | DRAM | DMEM | SIGNAL)
        if (detail & ~(SHARED | LOCAL | DRAM | DMEM | SIGNAL | SHALLOW | EARLY_LOCAL) or identity.bit_count() > 1 or
                bool(detail & SIGNAL) != (r["clients"] == "neither") or
                r["delay"] != (1 if detail & SHALLOW else 36) or
                detail & SHALLOW and not detail & SIGNAL or detail & EARLY_LOCAL and not detail & LOCAL or
                r["kind"] != "literal"):
            issues.append((r["sequence"], "observer selection"))
        if detail & DMEM and value not in (OLD, TAG | r["swap"]):
            issues.append((r["sequence"], "CPU payload tag"))
        if detail & LOCAL and r["local_value"] not in (OLD, TAG | r["swap"]):
            issues.append((r["sequence"], "RSP payload tag"))
        if detail & SIGNAL and (not r["sp_status"] & SIG3 or value & BUSY):
            issues.append((r["sequence"], "quiet signal guard"))
    return issues


def compatible(a, b, *, same_peer=True):
    names = ["release", "beam"]
    if same_peer and a["clients"] == "sp_dp":
        names += ["start", "end"]
    return (all(ready.meet(a, b, *names).values()) and
            not (a["ri_before"] ^ b["ri_before"]) & ~0x10000)


TRANSITIONS = {
    "busy": (("busy_rise", ("pre_idle", "offer_marker"), ("busy",)),
             ("busy_clear_after_offer", ("busy",), ("post_idle",))),
    "dram": (("terminal_dram", ("prior", "source"), ("terminal",)),),
    "dmem": (("cpu_dmem_new", ("old",), ("new",)),),
    "terminal_signal": (("terminal_signal", ("clear",), ("set",)),),
    "local_marker_13": (("rsp_dmem_read_13", ("before",), ("after",)),),
    "local_marker_25": (("rsp_dmem_read_25", ("before",), ("after",)),),
}


def edges(rows):
    """Find narrow observable edges using complete CPU read apertures."""
    results = []
    for key, cohort in sorted(ready.group(rows, COHORT).items()):
        for label, negative, positive in TRANSITIONS[key[4]]:
            candidates = []
            for a in cohort:
                if a["state"] not in negative:
                    continue
                for b in cohort:
                    if b["state"] not in positive or a["cut"] >= b["cut"] or not compatible(a, b):
                        continue
                    lo, hi = a["aperture"]["tap"][0], b["aperture"]["tap"][1]
                    if lo > hi:
                        continue
                    release_lo = min(a["aperture"]["release"][0], b["aperture"]["release"][0])
                    release_hi = max(a["aperture"]["release"][1], b["aperture"]["release"][1])
                    candidates.append(dict(width=hi - lo, epoch=[lo, hi],
                                           from_release=[lo - release_hi, hi - release_lo],
                                           rows=[a["sequence"], b["sequence"]],
                                           same_bank=a["ri_before"] == b["ri_before"]))
            def narrow(values):
                return min(values, key=lambda row: (row["width"], row["epoch"], row["rows"]), default=None)
            results.append(dict(zip(COHORT, key, strict=True), edge=label,
                                closest=narrow(candidates),
                                same_bank=narrow([a for a in candidates if a["same_bank"]])))
    return results


def peer_pairs(rows):
    fields = ("visit", "swap", "placement", "observe", "cut")
    pairs = []
    for key, cohort in sorted(ready.group(rows, fields).items()):
        clients = {r["clients"]: r for r in cohort}
        if not {"sp_dp", "sp_only"} <= clients.keys():
            continue
        a, b = clients["sp_dp"], clients["sp_only"]
        actual = ready.meet(a, b, "tap")["tap"]
        if actual and compatible(a, b, same_peer=False):
            pairs.append(dict(zip(fields, key, strict=True), states=[a["state"], b["state"]],
                              rows=[a["sequence"], b["sequence"]], tap_intersection=actual,
                              same_bank=a["ri_before"] == b["ri_before"],
                              end_vs_live_tap=difference(a["aperture"]["end"], a["aperture"]["tap"])))
    return pairs


def compare(actual, reference):
    fields = (*COHORT, "cut")
    by_key = {tuple(r[k] for k in fields): r for r in reference["rows"]}
    comparisons = []
    for a in actual["rows"]:
        key = tuple(a[k] for k in fields)
        if key not in by_key:
            continue
        b = by_key[key]
        comparisons.append(dict(zip(fields, key, strict=True),
                                actual=a["sequence"], reference=b["sequence"],
                                states=[a["state"], b["state"]],
                                tap_from_release_delta=difference(a["tap_from_release"], b["tap_from_release"]),
                                tap_delta=difference(a["aperture"]["tap"], b["aperture"]["tap"]),
                                actual_apertures=ready.meet(a, b, "release", "tap", "beam"),
                                same_bank=a["ri_before"] == b["ri_before"],
                                matches=compatible(a, b) and ready.meet(a, b, "tap")["tap"] is not None))
    return dict(reference=reference["sha256"], visits=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    issues = functional(report)
    edges_found = edges(report["rows"])
    matched = peer_pairs(report["rows"])
    comparisons = [compare(report, decode(path.read_bytes())) for path in args.reference]
    if args.json:
        args.json.write_text(json.dumps(dict(report=report, edges=edges_found, peer_pairs=matched,
                                              comparisons=comparisons, issues=issues), indent=2) + "\n")
    print(f"DSV5 {report['completed']}/{report['count']} visits, {len(issues)} guard problems")
    for issue in issues[:8]:
        print(issue)
    print("observations", dict(Counter((r["observe"], r["state"]) for r in report["rows"])))
    print("paired SP and DPC backgrounds", len(matched))
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
