#!/usr/bin/env python3
"""Decode the DIP2 offer crossover and preserve observed ordering windows."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_dpc_publication import (
    KEYS, OBSERVERS, OLD, PAGES, REWRITE, TAG, offer_labels,
)
from check_rdram_post_grant_row import difference, intersection, signed

HEADER = Struct(">18I")
ROW = Struct(">IIBBBBHHHH42I")
HEAD = (
    "magic version count completed flags stride owner owner_end line h v control "
    "code rsp_offer rsp_tap cpu_tap cpu_start cpu_end"
).split()
FIELDS = (
    "beam_before beam_at beam_lo beam_hi ri_before ri_after epoch "
    "owner_lo owner_hi release_lo release_hi start_lo start_hi end_lo end_hi tap_lo tap_hi "
    "dpc_done_lo dpc_done_hi sp_done_lo sp_done_hi demand_lo demand_hi "
    "tap_value local_value dp_current dp_end dp_status sp_status sp_dram sp_len mi ack "
    "tag_hi tag_lo source_word sham_word errors fullsync_lo fullsync_hi irq_lo irq_hi"
).split()
BACKGROUNDS = ("empty", "mapped", "parked")
STAMPS = ("beam", "owner", "release", "start", "end", "tap", "dpc_done", "sp_done", "demand")


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing DIP2 header")
    d = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True), sha256=sha256(raw).hexdigest(), rows=[])
    if (d["magic"], d["version"], d["stride"]) != (0x44495032, 1, ROW.size):
        raise ValueError("Unexpected DIP2 header")
    if d["completed"] > d["count"] or len(raw) != HEADER.size + d["count"] * ROW.size:
        raise ValueError("Unexpected DIP2 length or completed count")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i == d["completed"]:
            break
        row = dict(zip(KEYS + FIELDS, words, strict=True))
        row["observer"] = OBSERVERS[row["observer"]]
        row["background"] = BACKGROUNDS[row["live"]]
        row["source"] = PAGES[row["swap"]] + 0x2C0
        row["follower"] = PAGES[1 - row["swap"]] + 0x100
        row["local_slot"] = row["cut"] + 5 if row["observer"].startswith("local_") else None
        row["cpu_dpc_writes"] = row["background"] != "parked"
        a = {k: [signed(row[k + s] - row["epoch"]) for s in ("_lo", "_hi")] for k in STAMPS}
        row["aperture"] = a
        # Use this alias for offer_labels, which consumes the earlier DIP1 layout.
        a["cpu_tap"] = a["tap"]
        row["tap_before_pair"] = a["tap"][1] <= a["start"][0]
        row["tap_from_end"] = difference(a["tap"], a["end"]) if row["cpu_dpc_writes"] else None
        row["word"] = "B" if row["tag_hi"] == REWRITE | row["swap"] else "A"
        d["rows"].append(row)
    return d


def functional(d):
    problems = []
    if d["completed"] != d["count"] or d["flags"]:
        problems.append(["guest", d["flags"], d["completed"], d["count"]])
    if (d["owner"], d["owner_end"], d["line"], d["h"], d["v"], d["code"], d["rsp_offer"], d["rsp_tap"]) != (
        0x1D1080, 0x1D1400, 192, 0, 0x03FF0000, 0x80216000, 0x1B4, 0x650
    ):
        problems.append(["layout"])
    for i, r in enumerate(d["rows"], 1):
        a = r["aperture"]
        end = r["follower"] + 8 if r["cpu_dpc_writes"] else d["owner"]
        planned_tap = r["gate"] if r["local_slot"] is not None else r["cut"]
        before = planned_tap < r["gate"]
        old = TAG | r["swap"]
        new = REWRITE | r["swap"]
        if (r["sequence"] != i or r["flags"] or r["errors"]
                or a["start"][0] < r["gate"] or a["tap"][0] < planned_tap
                or any(a[k][1] < a[k][0] for k in ("owner", "release", "start", "end", "tap", "demand"))
                or a["end"][0] < a["start"][1] or a["demand"][0] < max(a["dpc_done"][1], a["sp_done"][1])
                or a["demand"][0] < 340 or r["tap_before_pair"] != before
                or not before and a["tap"][0] < a["end"][1]
                or (r["beam_before"] & 0x3FE, r["beam_at"] & 0x3FE) != (190, 192)
                or not r["ri_before"] & r["ri_after"] & 0x20000
                or r["dp_current"] != end or r["dp_end"] != end or r["dp_status"] & 0x740
                or r["sp_status"] & 0xD != 1 or r["sp_dram"] != r["source"] + 8
                or r["mi"] & 0x21 != 1 or r["ack"] & 0x21 or bool(r["irq_hi"]) != r["cpu_dpc_writes"]
                or r["tag_hi"] not in ((old, new) if r["observer"] == "source" else (old,))
                or r["tag_lo"] != 0x392ED5C8 | r["swap"]
                or r["source_word"] != (new if r["observer"] == "source" else old)
                or r["sham_word"] != (new if r["observer"] == "sham" else OLD)):
            problems.append([i, "guards"])
    return problems


def group(rows, fields):
    cells = defaultdict(list)
    for row in rows:
        cells[tuple(row[k] for k in fields)].append(row)
    return cells


def paired(a, b):
    x, y = (r["aperture"] for r in (a, b))
    return dict(
        beam=intersection(x["beam"], y["beam"]),
        owner=intersection(x["owner"], y["owner"]),
        launch=intersection(x["release"], y["release"]),
        start=intersection(x["start"], y["start"]),
        end=intersection(x["end"], y["end"]),
        tap=intersection(x["tap"], y["tap"]),
        end_delta=difference(y["end"], x["end"]),
        equal_refresh=a["ri_before"] == b["ri_before"],
    )


def marker_class(r):
    # A sample with SIG0 alone is inside the marker pair. It cannot
    # distinguish the RD_LEN write's two adjacent instruction slots.
    sigs = r["tap_value"] & 0x180
    return "post" if sigs & 0x100 else "inside" if sigs & 0x80 else "pre"


def summarize(d):
    rows = d["rows"]
    markers = []
    for key, cells in group([r for r in rows if r["observer"] == "cpu_status"],
                            ("visit", "swap", "delay", "gate", "background")).items():
        observed = offer_labels(cells)
        by_order = {
            name: offer_labels([r for r in cells if r["tap_before_pair"] == before])
            for name, before in (("before_start", True), ("after_end", False))
        }
        markers.append(dict(key=key, **observed, by_order=by_order, ordered=[
            dict(sequence=r["sequence"], cut=r["cut"], value=r["tap_value"], marker=marker_class(r),
                 placement="before_start" if r["tap_before_pair"] else "after_end",
                 start=r["aperture"]["start"], end=r["aperture"]["end"], rd=r["aperture"]["tap"],
                 cpu_dpc_writes=r["cpu_dpc_writes"])
            for r in sorted(cells, key=lambda r: r["cut"])
        ]))
    comparisons = []
    for key, cells in group(rows, ("visit", "swap", "delay", "gate", "cut", "observer")).items():
        controls = {r["background"]: r for r in cells}
        for modes in (("empty", "mapped"), ("parked", "empty"), ("parked", "mapped")):
            if not all(k in controls for k in modes):
                continue
            a, b = (controls[k] for k in modes)
            comparisons.append(dict(
                key=key, modes=modes, rows=[a["sequence"], b["sequence"]], **paired(a, b),
                value=[r["local_value"] if r["local_slot"] is not None else r["tap_value"] for r in (a, b)],
                words=[a["word"], b["word"]],
            ))
    source_controls = []
    for key, cells in group([r for r in rows if r["observer"] in ("source", "sham")],
                            ("visit", "swap", "delay", "gate", "cut", "background")).items():
        controls = {r["observer"]: r for r in cells}
        if controls.keys() == {"source", "sham"}:
            a, b = controls["source"], controls["sham"]
            source_controls.append(dict(key=key, rows=[a["sequence"], b["sequence"]],
                                        **paired(a, b), words=[a["word"], b["word"]]))
    return dict(d, markers=markers, comparisons=comparisons, source_controls=source_controls)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    problems = functional(report)
    print(json.dumps(dict(summarize(report) if args.summary else report, issues=problems), indent=2))
    return bool(args.check and problems)


if __name__ == "__main__":
    raise SystemExit(main())
