#!/usr/bin/env python3
"""Decode the quiet DSV2 readiness crossover and its separate observers."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_dpc_first_service import CLIENTS, HEAD, KINDS
from check_rdram_dpc_publication import OBSERVERS, OLD, PAGES, REWRITE, TAG
from check_rdram_post_grant_row import difference, intersection, signed

HEADER = Struct(">19I")
ROW = Struct(">BBBBHHHHBBBB32I")
KEYS = ("visit background swap observer delay gate cut probe kind clients direction reserved").split()
STAMPS = ("release start end tap dpc_done sp_done demand beam").split()
VALUES = ("ri_before ri_after tap_value local_value sp_status sp_dram sp_len tag_hi "
          "dp_current dp_status mi ack witness backing").split()
FIELDS = KEYS + ["flags", "epoch"] + [f"{name}_{b}" for name in STAMPS for b in ("lo", "hi")] + VALUES
COLOR_A, COLOR_B = 0xF801F801, 0x07C107C1
COHORT = ("visit", "swap", "delay", "gate")
KNOWN = {120: "dpc_then_sp", 276: "sp_then_dpc"}


def decode(raw, *, handoff=False, aperture=False, eligibility=False, cursor_aperture=False, pre_signal=False):
    if len(raw) < HEADER.size:
        raise ValueError("Missing DSV2 header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True), sha256=sha256(raw).hexdigest(), rows=[])
    magic = (0x50534731 if pre_signal else 0x44534131 if cursor_aperture else 0x44535635 if eligibility else
             0x44535634 if aperture else 0x44535633 if handoff else 0x44535632)
    if ((report["magic"], report["version"], report["stride"]) != (magic, 1, ROW.size)
            or report["completed"] > report["count"]
            or len(raw) != HEADER.size + report["count"] * ROW.size):
        raise ValueError("Unexpected DSV2 header or length")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i == report["completed"]:
            break
        r = dict(zip(FIELDS, words, strict=True), sequence=i + 1)
        r["kind"] = KINDS[r["kind"]]
        r["clients"] = CLIENTS[r["clients"]]
        r["observer"] = OBSERVERS[r["observer"]]
        shared = (handoff or aperture or eligibility or cursor_aperture or pre_signal) and bool(r["reserved"] & 1)
        r["sp_source"] = PAGES[1 - r["swap"] if shared else r["swap"]] + 0x2C0
        if handoff or aperture or eligibility or cursor_aperture or pre_signal:
            r["placement"] = "shared" if shared else "separate"
            r["cpu_current_tap"] = bool(r["reserved"] & 2)
            r["sp_clock_tap"] = bool(r["reserved"] & 4)
        r["dpc_source"] = PAGES[1 - r["swap"]] + 0x100
        r["probe_address"] = PAGES[r["probe"]] + 0x280
        r["probe_side"] = "sp" if r["probe"] == r["swap"] else "dpc"
        r["aperture"] = a = {
            name: [signed(r[f"{name}_{b}"] - r["epoch"]) for b in ("lo", "hi")] for name in STAMPS
        }
        r["demand_count"] = a["demand"][1] - a["demand"][0]
        if r["kind"] in KINDS[:4]:
            r["initial"], r["offered"] = (COLOR_B, COLOR_A) if r["direction"] else (COLOR_A, COLOR_B)
            r["capture"] = "initial" if r["witness"] == r["initial"] else (
                "replacement" if r["witness"] == r["offered"] else "other")
            r["store_from_end"] = difference(a["tap"], a["end"])
            first = max(a["end"][0], a["tap"][0]) if r["capture"] == "replacement" else a["end"][0]
            r["capture_outer_bound"] = [first, a["dpc_done"][1]]
        elif r["observer"] in ("source", "sham"):
            r["capture"] = "replacement" if r["tag_hi"] == (REWRITE | r["swap"]) else "initial"
            r["store_from_end"] = difference(a["tap"], a["end"]) if r["clients"] == "sp_dp" else None
        if r["observer"] == "cpu_status" and not r.get("cpu_current_tap"):
            r["marker"] = "post" if r["tap_value"] & 0x100 else "inside" if r["tap_value"] & 0x80 else "pre"
        if r["observer"].startswith("local_"):
            r["slot"] = r["cut"] + 5
        report["rows"].append(r)
    return report


def functional(d):
    problems = []
    if d["flags"] or d["completed"] != d["count"]:
        problems.append(("guest", d["flags"], d["completed"], d["count"]))
    pins = ("owner", "line", "h", "v", "code", "rsp_offer", "rsp_tap", "cpu_tap", "cpu_start",
            "cpu_end", "cpu_demand")
    if tuple(d[k] for k in pins) != (
        0x1D1080, 192, 0, 0x03FF0000, 0x80216000, 0x1B4, 0x650, 0x802164BC, 0x802164E4,
        0x802164F4, 0x802161C0,
    ):
        problems.append(("layout",))
    for r in d["rows"]:
        n, a = r["sequence"], r["aperture"]
        sp_live = r["clients"] in ("sp_dp", "sp_only")
        dp_live = r["clients"] in ("sp_dp", "dp_only")
        if r["flags"]:
            problems.append((n, "guest", r["flags"]))
        elif (r["dp_current"] != (r["dpc_source"] + 8 if dp_live else d["owner"])
              or r["dp_status"] & 0x740 or r["sp_status"] & 0x10D != 0x101
              or sp_live and r["sp_dram"] != r["sp_source"] + 8
              or r["mi"] & 0x21 != 1 or r["ack"] & 0x21 or not r["ri_before"] & r["ri_after"] & 0x20000
              or a["demand"][0] < max(340, a["sp_done"][1], a["dpc_done"][1])
              or a["start"][0] < r["gate"] or a["end"][0] < a["start"][1]
              or a["tap"][0] > a["tap"][1]):
            problems.append((n, "clock or retirement guards"))
        elif r["kind"] in KINDS[:4]:
            if (r["backing"] != (r["initial"] if r["kind"] in ("store_sham", "no_store") else r["offered"])
                    or r["capture"] == "other"
                    or r["kind"] != "command_store" and r["capture"] != "initial"):
                problems.append((n, "captured tag or backing"))
        elif r["observer"] in ("source", "sham"):
            initial, replacement = TAG | r["swap"], REWRITE | r["swap"]
            if r["observer"] == "source":
                if r["witness"] != replacement or r["backing"] != OLD or r["tag_hi"] not in (initial, replacement):
                    problems.append((n, "source-store tag"))
            elif r["witness"] != initial or r["backing"] != replacement or r["tag_hi"] != initial:
                problems.append((n, "source-store sham"))
    return problems


def group(rows, fields):
    cells = defaultdict(list)
    for row in rows:
        cells[tuple(row[k] for k in fields)].append(row)
    return cells


def meet(a, b, *names):
    return {name: intersection(a["aperture"][name], b["aperture"][name]) for name in names}


def compatible_pages(probes):
    matches = []
    for solo, other in (("sp_only", "dp_only"), ("dp_only", "sp_only")):
        if len(probes) == 2 and all(
            p[solo]["release"] and p[other]["release"]
            and abs(p[solo]["opening_delta"]) <= 2 and abs(p[other]["opening_delta"]) <= 2
            and abs(p[solo]["duration_delta"]) <= 1 and abs(p[other]["duration_delta"]) >= 3
            for p in probes.values()
        ):
            matches.append(solo)
    return matches


def page_comparisons(d):
    rows = d["rows"]
    marker_groups = group([r for r in rows if "marker" in r and r["clients"] == "sp_dp"], COHORT)
    out = []
    for key, visits in sorted(group([r for r in rows if r["kind"] == "page"], COHORT).items()):
        comparisons, joint = {}, []
        for side, probe in group(visits, ("probe_side",)).items():
            cells = {r["clients"]: r for r in probe}
            if not {"sp_dp", "dp_only", "sp_only"} <= cells.keys():
                continue
            both = cells.pop("sp_dp")
            joint.append(both)
            a = both["aperture"]
            comparisons[side[0]] = {client: dict(
                rows=[both["sequence"], control["sequence"]],
                counts=[both["demand_count"], control["demand_count"]],
                opening_delta=a["demand"][0] - control["aperture"]["demand"][0],
                duration_delta=both["demand_count"] - control["demand_count"],
                same_refresh=both["ri_before"] == control["ri_before"],
                **meet(both, control, "release", "start", "end"),
            ) for client, control in cells.items()}
        established = "unresolved"
        marks, matching = [], []
        for marker in marker_groups[key]:
            a = marker["aperture"]
            if len(joint) != 2 or any(not all(meet(r, marker, "release", "end").values()) for r in joint):
                continue
            matching.append(dict(row=marker["sequence"], state=marker["marker"],
                                 aperture=a["tap"], raw=marker["tap_value"]))
            if marker["marker"] == "pre" and a["tap"][0] >= max(r["aperture"]["dpc_done"][1] for r in joint):
                established = "dpc_then_sp"
            elif marker["marker"] == "post" and not marker["tap_value"] & 0xC and a["tap"][1] <= min(
                    r["aperture"]["end"][0] for r in joint):
                established = "sp_then_dpc"
            else:
                continue
            marks.append(marker["sequence"])
        low = max((x["aperture"][0] for x in matching if x["state"] == "pre"), default=None)
        high = min((x["aperture"][1] for x in matching if x["state"] == "post"), default=None)
        observed_offer = [low, high] if low is None or high is None or low <= high else None
        out.append(dict(zip(COHORT, key, strict=True), order=established, marker_rows=marks,
                        sp_status_visits=matching, sp_offer_outer_bound=observed_offer,
                        page_like=compatible_pages(comparisons), probes=comparisons))
    return out


def local_comparisons(rows):
    out = []
    for key, visits in sorted(group([r for r in rows if "slot" in r], COHORT).items()):
        by_client = {k[0]: {r["slot"]: r for r in v if r["observer"] == "local_tag"}
                     for k, v in group(visits, ("clients",)).items()}
        witnesses = {}
        for slot in sorted(by_client.get("sp_dp", {}).keys() & by_client.get("sp_only", {}).keys()):
            both, solo = (by_client[c][slot] for c in ("sp_dp", "sp_only"))
            if all(meet(both, solo, "release", "start", "end").values()):
                witnesses[slot] = [r["sequence"] for r in (both, solo)]
        brackets = {}
        for c, v in by_client.items():
            comparable = [r for slot, r in sorted(v.items()) if slot in witnesses]
            before = [r["slot"] for r in comparable if r["local_value"] == OLD]
            after = [r["slot"] for r in comparable if r["local_value"] == (TAG | r["swap"])]
            if after and any(slot >= min(after) for slot in before):
                brackets[c] = [None, None]  # Preserve irregular observations in the raw rows.
            else:
                brackets[c] = [max(before, default=None), min(after, default=None)]
        both, solo = (brackets.get(client, [None, None]) for client in ("sp_dp", "sp_only"))
        lag = difference(both, solo) if None not in (*both, *solo) else None
        out.append(dict(zip(COHORT, key, strict=True),
                        tag_slots=brackets, publication_slot_delta=lag, matched=witnesses))
    return out


def store_comparisons(rows):
    keys = COHORT + ("direction", "cut")
    out = {}
    for client, show, arm in (
        ("dp_only", lambda r: r["kind"] == "command_store", "dpc"),
        ("sp_only", lambda r: r["kind"] == "literal" and r["observer"] == "source", "sp"),
    ):
        matches = []
        for key, visits in sorted(group([r for r in rows if show(r)], keys).items()):
            cells = {r["clients"]: r for r in visits}
            if "sp_dp" not in cells or client not in cells:
                continue
            a, b = cells["sp_dp"], cells[client]
            common = meet(a, b, "release", "start", "end", "tap")
            if all(common.values()):
                matches.append(dict(zip(keys, key, strict=True), apertures=common,
                                    captured=[a["capture"], b["capture"]], rows=[a["sequence"], b["sequence"]]))
        out[arm] = matches
    return out


def summarize(d):
    return dict(page=page_comparisons(d), local=local_comparisons(d["rows"]),
                stores=store_comparisons(d["rows"]))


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
    print(f"DSV2 {report['completed']}/{report['count']} visits, {len(problems)} guard problems")
    for problem in problems[:8]:
        print(problem)
    for row in sorted(group(summary["page"], ("delay", "gate")).items()):
        (delay, gate), visits = row
        if gate in KNOWN or any(v["page_like"] for v in visits):
            print(delay, gate, dict(Counter(tuple(v["page_like"]) for v in visits)))
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
