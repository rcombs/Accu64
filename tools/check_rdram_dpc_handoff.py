#!/usr/bin/env python3
"""Decode DSV3's SP-first placement cross and preserve separate device apertures."""

import argparse
from collections import Counter
import json
from pathlib import Path

import check_rdram_dpc_ready as ready
from check_rdram_dpc_publication import OLD, TAG
from check_rdram_post_grant_row import difference


def decode(raw):
    return ready.decode(raw, handoff=True)


def functional(d):
    issues = ready.functional(d)
    for r in d["rows"]:
        n = r["sequence"]
        if (r["reserved"] & ~7 or r["kind"] == "page" and r["placement"] != "separate"
                or r["cpu_current_tap"] and r["tap_value"] not in (d["owner"], r["dpc_source"], r["dpc_source"] + 8)
                or r["sp_clock_tap"] and (r["local_value"] not in (OLD, TAG | r["swap"])
                    or r["tap_value"] & 0x200 and not r["tap_value"] & 0x400
                    or r["tap_value"] & 0x400 and not r["tap_value"] & 0x100
                    or r["sp_status"] & 0x600 != 0x600)):
            issues.append((n, "placement or independent tap"))
    return issues


def window(opening, closing):
    lo = max(opening, default=None)
    hi = min(closing, default=None)
    if lo is not None and hi is not None and lo > hi:
        return None  # Observed states do not bound a single edge in this cohort.
    return [lo, hi]


def clock_rows(rows):
    """Keep the SIG3/LW/SIG2 observation separate from the public BUSY edge."""
    out = []
    for key, visits in sorted(ready.group(
            [r for r in rows if r["sp_clock_tap"] or r["cpu_current_tap"]],
            ready.COHORT + ("placement", "clients")).items()):
        points = []
        for r in sorted(visits, key=lambda r: r["aperture"]["tap"]):
            a = r["aperture"]
            point = dict(row=r["sequence"], count=a["tap"], release=a["release"], end=a["end"],
                         raw=r["tap_value"])
            if r["cpu_current_tap"]:
                point["current_offset"] = r["tap_value"] - r["dpc_source"]
            else:
                point["offer"] = r["marker"]
                point["tag_clock"] = "after" if r["tap_value"] & 0x200 else (
                    "inside" if r["tap_value"] & 0x400 else "before")
                point["tag"] = "old" if r["local_value"] == OLD else "new"
                point["busy"] = bool(r["tap_value"] & 4)
            points.append(point)
        out.append(dict(zip(ready.COHORT + ("placement", "clients"), key, strict=True),
                        observations=points))
    return out


def capture_bounds(rows):
    """Compare posted-word selection with matched public SP retirement samples."""
    clocks = ready.group([r for r in rows if r["sp_clock_tap"] and r["clients"] == "sp_dp"],
                         ready.COHORT + ("placement",))
    bounds = []
    for r in rows:
        if r["kind"] != "command_store" or r["clients"] != "sp_dp":
            continue
        key = tuple(r[k] for k in ready.COHORT + ("placement",))
        choices = [s for s in clocks[key] if s["marker"] == "post"
                   and all(ready.meet(r, s, "release", "start", "end").values())]
        busy = window([s["aperture"]["tap"][0] for s in choices if s["tap_value"] & 4],
                      [s["aperture"]["tap"][1] for s in choices if not s["tap_value"] & 4])
        data = r["capture_outer_bound"]
        delta = difference(data, busy) if busy and None not in busy else None
        order = "unresolved"
        if delta:
            if delta[0] > 0:
                order = "public_busy_clear_then_data"
            elif delta[1] < 0:
                order = "data_then_public_busy_clear"
        bounds.append(dict(row=r["sequence"], choice=r["capture"], public_busy_clear=busy,
                           command_capture=data, capture_minus_busy_clear=delta,
                           observable_order=order, sp_status_rows=[s["sequence"] for s in choices]))
    return bounds


def reciprocal(rows):
    fields = ready.COHORT + ("kind", "observer", "clients", "direction", "cut")
    out = []
    for key, items in sorted(ready.group(
            [r for r in rows if r["kind"] == "command_store" or r["observer"] == "source"],
            fields).items()):
        cells = {r["placement"]: r for r in items}
        if cells.keys() != {"shared", "separate"}:
            continue
        a, b = (cells[p] for p in ("separate", "shared"))
        common = ready.meet(a, b, "release", "start", "end", "tap")
        if all(common.values()):
            out.append(dict(zip(fields, key, strict=True), apertures=common,
                            captured=[a["capture"], b["capture"]], rows=[a["sequence"], b["sequence"]]))
    return out


def summarize(d):
    rows = d["rows"]
    cases = {name: [r for r in rows if r["placement"] == name] for name in ("separate", "shared")}
    return dict(
        page=ready.page_comparisons(dict(rows=cases["separate"])),
        local={p: ready.local_comparisons(r) for p, r in cases.items()},
        stores={p: ready.store_comparisons(r) for p, r in cases.items()},
        clock=clock_rows(rows), command_bounds=capture_bounds(rows), reciprocal=reciprocal(rows),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    issues = functional(report)
    summary = summarize(report)
    if args.json:
        args.json.write_text(json.dumps(dict(report, issues=issues, summary=summary), indent=2) + "\n")
    print(f"DSV3 {report['completed']}/{report['count']} visits, {len(issues)} guard problems")
    for problem in issues[:8]:
        print(problem)
    for p, samples in summary["stores"].items():
        print(p, Counter((r["gate"], tuple(r["captured"])) for r in samples["dpc"]))
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
