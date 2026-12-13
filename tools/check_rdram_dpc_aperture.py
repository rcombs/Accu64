#!/usr/bin/env python3
"""Decode DSV4's independent CURRENT, CPU writer, and SP ready observations."""

import argparse
from collections import Counter
import json
from pathlib import Path

import check_rdram_dpc_ready as ready
from check_rdram_dpc_publication import OLD, REWRITE, TAG
from check_rdram_post_grant_row import difference


def decode(raw):
    d = ready.decode(raw, aperture=True)
    for r in d["rows"]:
        r["sham"] = bool(r["reserved"] & 32)
        r["adjacent"] = bool(r["reserved"] & 8)
        r["bare_store"] = bool(r["reserved"] & 16)
        a = r["aperture"]
        r["tap_count"] = a["tap"][1] - a["tap"][0]
        if r["cpu_current_tap"]:
            r["cursor_state"] = ("sham" if r["sham"] else
                                 {d["owner"]: "prior", r["dpc_source"]: "start",
                                  r["dpc_source"] + 8: "end"}.get(r["tap_value"], "other"))
        if r["sp_clock_tap"]:
            r["local_tag"] = "old" if r["local_value"] == OLD else "new"
            r["local_marker"] = "after" if r["tap_value"] & 0x200 else (
                "inside" if r["tap_value"] & 0x400 else "before")
            r["end_vs_sp"] = classify_phase(r)
        if r["observer"] == "local_end":
            r["rsp_end_state"] = ("offered" if r["local_value"] == r["dpc_source"] + 8 else
                                  "prior" if r["local_value"] == d["owner"] else "other")
    return d


def classify_phase(r):
    if r["clients"] != "sp_dp":
        return "parked_dpc"
    if r["marker"] != "post":
        return "unresolved"
    a, status = r["aperture"], r["tap_value"]
    if status & 4 and a["end"][1] < a["tap"][0]:
        return "end_before_busy_sample"
    if not status & 0xC and r["local_marker"] == "after" and r["local_tag"] == "new" and a["tap"][1] < a["end"][0]:
        return "published_before_end"
    return "unresolved"


def functional(d):
    issues = ready.functional(d)
    for r in d["rows"]:
        n, detail = r["sequence"], r["reserved"]
        if detail & ~63 or r.get("cursor_state") == "other":
            issues.append((n, "unsupported observer or CURRENT"))
        if (r["adjacent"] and not r["cpu_current_tap"]
                or r["bare_store"] and r["kind"] not in ("command_store", "store_sham")
                or r["sham"] and r["kind"] != "store_sham" and not (r["cpu_current_tap"] and r["adjacent"])):
            issues.append((n, "unsupported tap policy"))
        if r["cpu_current_tap"] and r["sham"] and r["tap_value"] != (REWRITE | r["swap"]):
            issues.append((n, "register-only read control"))
        if r["sp_clock_tap"] and (
            r["local_value"] not in (OLD, TAG | r["swap"])
            or r["tap_value"] & 0x200 and not r["tap_value"] & 0x400
            or r["tap_value"] & 0x400 and not r["tap_value"] & 0x100
            or r["sp_status"] & 0x600 != 0x600
        ):
            issues.append((n, "SP-local marker order"))
    return issues


def phase(a, b):
    overlap = ready.meet(a, b, "release", "start", "end", "beam")
    # The bank bit can alternate across fields. Keep its equality separately
    # from the programmed refresh fields and the actual beam aperture.
    same_configuration = (a["ri_before"] ^ b["ri_before"]) & ~0x10000 == 0
    return overlap if all(overlap.values()) and same_configuration else None


def cursor_pairs(rows):
    keys = ready.COHORT + ("cut", "adjacent")
    pairs = []
    for key, visits in sorted(ready.group(
            [r for r in rows if r["cpu_current_tap"] and not r["sham"]], keys).items()):
        cells = {(r["placement"], r["clients"]): r for r in visits}
        for first, second in (
            (("separate", "sp_dp"), ("shared", "sp_dp")),
            (("separate", "sp_dp"), ("separate", "dp_only")),
            (("shared", "sp_dp"), ("shared", "dp_only")),
        ):
            if first not in cells or second not in cells:
                continue
            a, b = cells[first], cells[second]
            common = phase(a, b)
            tap = ready.meet(a, b, "tap")["tap"]
            if common and tap:
                pairs.append(dict(zip(keys, key, strict=True), arms=[first, second],
                                  rows=[a["sequence"], b["sequence"]], states=[a["cursor_state"], b["cursor_state"]],
                                  apertures=dict(common, tap=tap), same_refresh_bank=a["ri_before"] == b["ri_before"]))
    return pairs


def cursor_edges(rows):
    keys = ready.COHORT + ("placement", "clients", "adjacent")
    edges = []
    for key, visits in sorted(ready.group(
            [r for r in rows if r["cpu_current_tap"] and not r["sham"]], keys).items()):
        old = [r for r in visits if r["cursor_state"] in ("prior", "start")]
        new = [r for r in visits if r["cursor_state"] == "end"]
        candidates = []
        for a in old:
            for b in new:
                if a["aperture"]["tap"][0] > b["aperture"]["tap"][1] or not phase(a, b):
                    continue
                edge = [a["aperture"]["tap"][0], b["aperture"]["tap"][1]]
                candidates.append((edge[1] - edge[0], edge, a["sequence"], b["sequence"],
                                   a["ri_before"] == b["ri_before"]))
        shortest = min(candidates, default=None)
        same_bank = min((c for c in candidates if c[-1]), default=None)
        edges.append(dict(zip(keys, key, strict=True), edge=shortest, edge_same_bank=same_bank))
    return edges


def cursor_paths(rows):
    keys = ready.COHORT + ("placement", "clients", "cut")
    paths = []
    for key, visits in sorted(ready.group(
            [r for r in rows if r["cpu_current_tap"] and not r["sham"]], keys).items()):
        cells = {r["adjacent"]: r for r in visits}
        if len(cells) != 2:
            continue
        adjacent, original = cells[True], cells[False]
        common = phase(adjacent, original)
        if common:
            a, b = adjacent["aperture"]["tap"], original["aperture"]["tap"]
            paths.append(dict(zip(keys, key, strict=True), rows=[adjacent["sequence"], original["sequence"]],
                              taps=[a, b], states=[adjacent["cursor_state"], original["cursor_state"]],
                              issue_delta=a[0] - b[0], duration_delta=adjacent["tap_count"] - original["tap_count"],
                              apertures=common, same_refresh_bank=adjacent["ri_before"] == original["ri_before"]))
    return paths


def writer_pairs(rows):
    keys = ready.COHORT + ("placement", "clients", "kind", "direction", "cut")
    out = []
    for key, visits in sorted(ready.group(
            [r for r in rows if r["kind"] in ("command_store", "store_sham")], keys).items()):
        cells = {r["bare_store"]: r for r in visits}
        if len(cells) != 2:
            continue
        bare, sync = cells[True], cells[False]
        common = phase(bare, sync)
        if common:
            a, b = bare["aperture"]["tap"], sync["aperture"]["tap"]
            out.append(dict(zip(keys, key, strict=True), rows=[bare["sequence"], sync["sequence"]],
                            apertures=common, taps=[a, b], issue_delta=a[0] - b[0],
                            close_delta=a[1] - b[1], duration_delta=bare["tap_count"] - sync["tap_count"],
                            captured=[bare["capture"], sync["capture"]],
                            same_refresh_bank=bare["ri_before"] == sync["ri_before"]))
    return out


def paired_color_current(rows, edges):
    """Join each writer to separately observed CURRENT and edge brackets."""
    keys = ready.COHORT + ("placement", "clients")
    currents = ready.group([r for r in rows if r["cpu_current_tap"] and not r["sham"]], keys)
    edge_cells = ready.group(edges, keys)
    out = []
    for r in rows:
        if r["kind"] != "command_store":
            continue
        key = tuple(r[k] for k in keys)
        matches = []
        for cursor in currents[key]:
            if not phase(r, cursor):
                continue
            delta = difference(cursor["aperture"]["tap"], r["aperture"]["tap"])
            matches.append(dict(row=cursor["sequence"], cursor=cursor["cursor_state"],
                                current_minus_store=delta, adjacent=cursor["adjacent"],
                                same_refresh_bank=cursor["ri_before"] == r["ri_before"]))
        bounds = []
        for edge_trial in edge_cells[key]:
            edge = edge_trial["edge_same_bank"] or edge_trial["edge"]
            if edge is None:
                continue
            _, aperture, first, last, _ = edge
            a, b = (rows[i - 1] for i in (first, last))
            if not phase(r, a) or not phase(r, b):
                continue
            delta = difference(aperture, r["capture_outer_bound"])
            bounds.append(dict(rows=[first, last], adjacent=edge_trial["adjacent"], edge=aperture,
                               cursor_minus_capture=delta,
                               same_refresh_bank=r["ri_before"] == a["ri_before"] == b["ri_before"],
                               order="capture_then_cursor" if delta[0] > 0 else
                                     "cursor_then_capture" if delta[1] < 0 else "unresolved"))
        out.append(dict(row=r["sequence"], color=r["capture"], currents=matches, edges=bounds))
    return out


def summarize(d):
    rows = d["rows"]
    edges = cursor_edges(rows)
    return dict(
        cursor_pairs=cursor_pairs(rows), cursor_edges=edges, cursor_paths=cursor_paths(rows), writers=writer_pairs(rows),
        colors=paired_color_current(rows, edges),
        phase_rows=[dict(row=r["sequence"], gate=r["gate"], placement=r["placement"],
                         observation=r["end_vs_sp"]) for r in rows if r["sp_clock_tap"]],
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
    print(f"DSV4 {report['completed']}/{report['count']} visits, {len(issues)} guard problems")
    for item in issues[:8]:
        print(item)
    print("same-issue writers", Counter(tuple(p["captured"]) for p in summary["writers"] if not p["issue_delta"]))
    print("SP phase observations", Counter((r["gate"], r["observation"]) for r in summary["phase_rows"]))
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
