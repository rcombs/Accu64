#!/usr/bin/env python3
"""Decode #1361 first-line DMA observations and their matched CACHE controls."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">11I")
ROW = struct.Struct(">60I")
VIDEO = ("blank", "visible", "shifted")
MODES = ("dry", "dma", "before", "after")
TIMING = ("edge_before", "edge_after", "line_at_arm", "line_after_order", "issue_begin",
          "issue_end", "order_begin", "order_end", "sync_end", "value", "line_end",
          "prime_errors", "writeback_errors", "invalid_errors")
DEVICES = ("sp", "dp", "mi", "ai", "length", "pi", "si", "vi", "horizontal")


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(window, base):
    return [delta(window[0], base[1]), delta(window[1], base[0])]


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def decode(raw):
    magic, version, count, failed, target, distinct, code, origin, source, delays, shift = HEADER.unpack_from(raw)
    if (magic, version) != (0x49585031, 1) or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid #1361 publication packet")
    rows = []
    for n, w in enumerate(ROW.iter_unpack(raw[HEADER.size:]), 1):
        seq, error, visit, video, delay, mode, fourth, offset = w[:8]
        if seq != n or video >= len(VIDEO) or mode >= len(MODES) or visit > 1 or fourth > 1:
            raise ValueError(f"Inconsistent visit {n}")
        timings = dict(zip(TIMING, w[8:22], strict=True))
        edge = w[8:10]
        release = w[22:24]
        body = mode < 2
        rows.append(dict(sequence=seq, error=error, visit=visit, video=VIDEO[video], loops=delay,
                         mode=MODES[mode], dirty=3 + fourth, offset=delta(offset, 0), timings=timings,
                         release=list(release), release_after_edge=relative(release, edge),
                         marker=relative(w[25:27], release) if not body else None, cause=w[27],
                         issue_phase=relative((w[12], w[12]), edge) if body else None,
                         issue_count=delta(w[13], w[12]) if body else None,
                         ordered_count=delta(w[15], w[14]) if body else None,
                         before=dict(zip(DEVICES, w[28:37], strict=True)),
                         after=dict(zip(DEVICES, w[37:46], strict=True)),
                         vi_origin=w[46], tag=w[47], sp_before=list(w[48:51]), sp_after=list(w[51:54]),
                         terminal_pc=w[54], mi_ack=w[55], payload=list(w[56:58]), guards=list(w[58:60]),
                         first_line={0x180c: "old", 0x290c: "new"}.get(w[56]) if mode == 1 else None))
    return dict(sha256=sha256(raw).hexdigest(), count=count, failed=failed, target=target, distinct=distinct,
                code=code, origin=origin, source=source, delays=delays, shift_dots=shift, rows=rows)


def comparisons(packet):
    rows = [r for r in packet["rows"] if not r["error"]]

    def group(r):
        return r["visit"], r["video"], r["loops"]

    clocks = {(group(r), r["mode"]): r for r in rows if r["marker"] is not None}
    data = {(group(r), r["offset"], r["dirty"], r["mode"]): r for r in rows if r["issue_phase"] is not None}
    fourth = []
    observer = []
    transitions = defaultdict(list)
    for (key, offset, dirty, mode), r in data.items():
        if dirty == 4 and (p := data.get((key, offset, 3, mode))):
            if overlap(p["issue_phase"], r["issue_phase"]):
                fourth.append(dict(visit=r["visit"], video=r["video"], loops=r["loops"], offset=offset,
                                   mode=mode, sequences=[p["sequence"], r["sequence"]],
                                   issue_four_minus_three=r["issue_count"] - p["issue_count"]))
        if mode != "dma":
            continue
        a = clocks.get((key, "before"))
        b = clocks.get((key, "after"))
        issue_relative_to_release = relative(
            (r["timings"]["issue_begin"], r["timings"]["issue_begin"]), r["release"])
        if a and b and all(overlap(r["release_after_edge"], x["release_after_edge"]) for x in (a, b)):
            # The separate clock visits measure CPU visibility of the signals.
            # Propagation and DMA service can separate this from source sampling.
            opening = issue_relative_to_release
            r["offer_markers_after_issue_begin"] = [a["marker"][0] - opening[1], b["marker"][1] - opening[0]]
            closing = relative((r["timings"]["issue_end"], r["timings"]["issue_end"]), r["release"])
            r["offer_markers_after_issue_end"] = [a["marker"][0] - closing[1], b["marker"][1] - closing[0]]
            r["offer_marker_sequences"] = [a["sequence"], b["sequence"]]
        transitions[r["visit"], r["video"], offset, dirty].append(r)
        sham = data.get((key, offset, dirty, "dry"))
        if sham and overlap(r["issue_phase"], sham["issue_phase"]):
            observer.append(dict(visit=r["visit"], video=r["video"], offset=offset, loops=r["loops"], dirty=dirty,
                                 sequences=[sham["sequence"], r["sequence"]],
                                 issue_dma_minus_dry=r["issue_count"] - sham["issue_count"],
                                 ordered_dma_minus_dry=r["ordered_count"] - sham["ordered_count"]))
    return dict(dma_minus_dry=observer, fourth_minus_third=fourth, sampled_sweeps=[
        dict(visit=k[0], video=k[1], offset=k[2], dirty=k[3],
             samples=[dict(sequence=x["sequence"], loops=x["loops"], first_line=x["first_line"],
                           offer_markers_after_issue_begin=x.get("offer_markers_after_issue_begin"))
                      for x in sorted(values, key=lambda x: x["loops"])])
        for k, values in transitions.items()
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--allow-failures", action="store_true")
    args = parser.parse_args()
    reports = []
    for path in args.packets:
        report = decode(path.read_bytes())
        matches = comparisons(report)
        report["failure_counts"] = dict(Counter(r["error"] for r in report["rows"]))
        report["observer_pairs"] = len(matches["dma_minus_dry"])
        report["fourth_pairs"] = len(matches["fourth_minus_third"])
        if args.summary:
            report["dma_words"] = dict(Counter(r["first_line"] for r in report.pop("rows") if r["mode"] == "dma"))
        else:
            report.update(matches)
        reports.append(report)
    print(json.dumps(reports, indent=2))
    if not args.allow_failures and any(r["failed"] or r["count"] != 132 * r["delays"] for r in reports):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
