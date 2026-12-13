#!/usr/bin/env python3
"""Decode the first mapped command's color tag separately from DPC CURRENT."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_dpc_crossover import FIELDS, STAMPS
from check_rdram_dpc_publication import KEYS, OBSERVERS, PAGES
from check_rdram_post_grant_row import difference, intersection, signed

HEADER = Struct(">19I")
ROW = Struct(">IIBBBBHHHH54I")
HEAD = (
    "magic version count completed flags stride owner line h v control code "
    "rsp_offer rsp_tap cpu_tap cpu_start cpu_end cpu_demand color_image"
).split()
EXTRA = (
    "kind clients direction store_address initial offered backing color reference guard "
    "late_write_lo late_write_hi"
).split()
KINDS = ("command_store", "no_store", "after_drain_store", "store_sham", "literal", "page")
CLIENTS = ("sp_dp", "dp_only", "sp_only", "neither")
SENTINEL = 0xBDEFBDEF
REFERENCE = 0xFFFF1235


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing DSV1 header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True), rows=[], sha256=sha256(raw).hexdigest())
    expected = HEADER.size + report["count"] * ROW.size
    if ((report["magic"], report["version"], report["stride"]) != (0x44535631, 1, ROW.size)
            or report["completed"] > report["count"] or len(raw) != expected):
        raise ValueError("Unexpected DSV1 header or length")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i == report["completed"]:
            break
        r = dict(zip(KEYS + FIELDS + EXTRA, words, strict=True))
        r["kind"] = KINDS[r["kind"]]
        r["clients"] = CLIENTS[r["clients"]]
        r["observer"] = OBSERVERS[r["observer"]]
        r["sp_source"] = PAGES[r["swap"]] + 0x2C0
        r["dpc_source"] = PAGES[1 - r["swap"]] + 0x100
        r["demand_address"] = PAGES[r["probe"]] + 0x280
        a = {stem: [signed(r[stem + suffix] - r["epoch"]) for suffix in ("_lo", "_hi")]
             for stem in (*STAMPS, "fullsync", "irq", "late_write") if r[stem + "_hi"]}
        r["aperture"] = a
        r["store_bracket"] = a.get("tap") if r["store_address"] else a.get("late_write")
        r["captured"] = capture_label(r)
        if r["captured"] and "end" in a and "dpc_done" in a:
            lo = a["end"][0]
            if r["captured"] == "replacement" and r["store_bracket"]:
                lo = max(lo, r["store_bracket"][0])
            r["capture_outer_bound"] = [lo, a["dpc_done"][1]]
        if "demand" in a:
            r["demand_count"] = a["demand"][1] - a["demand"][0]
        report["rows"].append(r)
    return report


def capture_label(row):
    if row["kind"] not in KINDS[:4] or row["clients"] in ("sp_only", "neither"):
        return None
    if row["color"] == row["initial"]:
        return "initial"
    if row["color"] == row["offered"]:
        return "replacement"
    return None


def functional(report):
    issues = []
    if report["completed"] != report["count"] or report["flags"]:
        issues.append(["guest", report["completed"], report["count"], report["flags"]])
    if tuple(report[k] for k in ("owner", "line", "h", "v", "code", "rsp_offer", "rsp_tap")) != (
        0x1D1080, 192, 0, 0x03FF0000, 0x80216000, 0x1B4, 0x650
    ):
        issues.append(["layout"])
    for n, r in enumerate(report["rows"], 1):
        if r["flags"] or r["errors"]:
            issues.append([n, r["flags"], r["errors"]])
            continue
        a = r["aperture"]
        dp_live = r["clients"] in ("sp_dp", "dp_only")
        sp_live = r["clients"] in ("sp_dp", "sp_only")
        end = r["dpc_source"] + 8 if dp_live else report["owner"]
        if (r["sequence"] != n or r["dp_current"] != end or r["dp_end"] != end
                or r["dp_status"] & 0x740 or r["sp_status"] & 0x10D != 0x101
                or sp_live and r["sp_dram"] != r["sp_source"] + 8
                or r["mi"] & 0x21 != 1 or r["ack"] & 0x21
                or bool(r["irq_hi"]) != dp_live
                or not (r["ri_before"] & r["ri_after"] & 0x20000)
                or (r["beam_before"] & 0x3FE, r["beam_at"] & 0x3FE) != (190, 192)
                or a["demand"][0] < max(340, a["dpc_done"][1], a["sp_done"][1])
                or r.get("capture_outer_bound", (0, 0))[0] > r.get("capture_outer_bound", (0, 0))[1]):
            issues.append([n, "device or clock"])
        if r["kind"] in KINDS[:4]:
            backed = r["initial"] if r["kind"] in ("no_store", "store_sham") else r["offered"]
            if (r["backing"] != backed or r["guard"] != SENTINEL
                    or dp_live and (not r["captured"] or r["reference"] != REFERENCE)
                    or dp_live and r["kind"] != "command_store" and r["captured"] != "initial"
                    or not dp_live and (r["color"], r["reference"]) != (SENTINEL, SENTINEL)
                    or r["kind"] == "command_store" and r["store_address"] != 0xA0000000 | (r["dpc_source"] + 4)
                    or r["kind"] == "store_sham" and r["store_address"] != 0xA0000000 | (r["sp_source"] + 0x10)
                    or r["kind"] == "after_drain_store" and a["late_write"][0] < a["dpc_done"][1]):
                issues.append([n, "command, backing, or audit"])
    return issues


def group(rows, fields):
    groups = defaultdict(list)
    for r in rows:
        groups[tuple(r[k] for k in fields)].append(r)
    return groups


def summarize(report):
    by_gate = []
    keys = ("gate", "clients", "kind")
    for key, rows in sorted(group(report["rows"], keys).items()):
        counts = Counter(r["captured"] or "unobserved" for r in rows)
        by_gate.append(dict(zip(keys, key, strict=True), captured=dict(counts)))

    # Do not collapse the source/command/parked visits into a single order.
    # Preserve matching tap and END openings, with all other apertures in rows.
    keys = ("visit", "swap", "gate", "direction", "cut")
    tagged = group([r for r in report["rows"] if r["kind"] == "command_store"], keys)
    command_pairs = [
        dict(zip(keys, key, strict=True), visits=[both["sequence"], solo["sequence"]],
             end=intersection(both["aperture"]["end"], solo["aperture"]["end"]),
             store=intersection(both["store_bracket"], solo["store_bracket"]),
             captured=[both["captured"], solo["captured"]])
        for key, rows in sorted(tagged.items())
        for both in rows if both["clients"] == "sp_dp"
        for solo in rows if solo["clients"] == "dp_only"
        if intersection(both["aperture"]["release"], solo["aperture"]["release"])
    ]

    # The page data report signed durations even when issue/end age or the
    # solo controls fail to separate possible orders. A latency alone never
    # classifies first command service.
    keys = ("visit", "swap", "gate", "probe")
    page_pairs = []
    for key, rows in sorted(group([r for r in report["rows"] if r["kind"] == "page"], keys).items()):
        cells = {r["clients"]: r for r in rows}
        if len(cells) != len(CLIENTS):
            continue
        both = cells["sp_dp"]
        a = both["aperture"]
        comparisons = {}
        for name in CLIENTS[1:]:
            control = cells[name]
            b = control["aperture"]
            comparisons[name] = dict(
                signed_count=both["demand_count"] - control["demand_count"],
                demand_open_delta=b["demand"][0] - a["demand"][0],
                same_refresh=both["ri_before"] == control["ri_before"],
                end_to_demand_delta=difference(difference(a["demand"], a["end"]),
                                               difference(b["demand"], b["end"])),
            )
        page_pairs.append(dict(zip(keys, key, strict=True),
                               visits={name: r["sequence"] for name, r in cells.items()},
                               counts={name: r["demand_count"] for name, r in cells.items()},
                               order="unresolved", comparisons=comparisons))
    markers = group(
        [r for r in report["rows"] if r["kind"] == "literal" and r["observer"] == "cpu_status"
         and r["clients"] == "sp_dp"],
        ("visit", "swap", "gate"),
    )
    page_history = []
    for key, probes in sorted(group(page_pairs, ("visit", "swap", "gate")).items()):
        history = dict(zip(("visit", "swap", "gate"), key, strict=True), order="unresolved", markers=[])
        if len(probes) != 2:
            continue
        both_rows = [report["rows"][p["visits"]["sp_dp"] - 1] for p in probes]
        offers = [r["aperture"]["end"] for r in both_rows]
        release = intersection(*(r["aperture"]["release"] for r in both_rows))
        for r in markers[key]:
            a = r["aperture"]
            if not intersection(a["release"], release):
                continue
            if not all(intersection(a["end"], offer) for offer in offers):
                continue
            # A before-offer SIG0-clear sample after both DPC completions,
            # or a post-offer BUSY-clear sample before both DPC offers.
            if not r["tap_value"] & 0x180 and a["tap"][0] >= max(
                b["aperture"]["dpc_done"][1] for b in both_rows
            ):
                history["order"] = "dpc_then_sp"
            elif r["tap_value"] & 0x10C == 0x100 and a["tap"][1] <= min(o[0] for o in offers):
                history["order"] = "sp_then_dpc"
            else:
                continue
            history["markers"].append(r["sequence"])

        history["opening_counts"] = {
            name: [report["rows"][p["visits"][name] - 1]["aperture"]["demand"][0] for p in probes]
            for name in CLIENTS
        }
        history["compatible_solos"] = []
        for favored, other in (("sp_only", "dp_only"), ("dp_only", "sp_only")):
            # Resolving a page requires reciprocal evidence. Allow one
            # Count of endpoint quantization plus up to two Count opening
            # skew. Keep raw opens and refresh snapshots for stricter joins.
            if all(abs(p["comparisons"][favored]["signed_count"]) <= 1
                   and abs(p["comparisons"][favored]["demand_open_delta"]) <= 2
                   and abs(p["comparisons"][other]["signed_count"]) >= 3
                   and abs(p["comparisons"][other]["demand_open_delta"]) <= 2
                   for p in probes):
                history["compatible_solos"].append(favored)
        page_history.append(history)
    return dict(captured=by_gate, command_pairs=command_pairs, page_pairs=page_pairs, page_history=page_history)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    problems = functional(report)
    summary = summarize(report)
    if args.json:
        args.json.write_text(json.dumps(dict(report, issues=problems, summary=summary), indent=2) + "\n")
    print(f"DSV1 {report['completed']}/{report['count']} visits, {len(problems)} guard problems")
    for entry in summary["captured"]:
        if entry["kind"] == "command_store":
            print(entry["gate"], entry["clients"], entry["captured"])
    for problem in problems[:8]:
        print(problem)
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
