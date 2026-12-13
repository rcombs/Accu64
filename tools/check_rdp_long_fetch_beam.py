#!/usr/bin/env python3
"""Decode RFB1/RFB2 and pair scanout arms by actual END and sample apertures."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_staggered_clock import (
    DMA, GUARD, MI_DP, SLOTS, age, bracket_edge, edge_delta, intersection, sample, signed, span,
)

HEADER = Struct(">28I")
ROW = Struct(">140I")
LAUNCHES = (144, 272)
FIRST_CUTS = tuple(range(32, 305, 16)) + (336, 400)
ROWS = 2 * len(LAUNCHES) * len(FIRST_CUTS) * 2
PAUSE_LINES = (192, 194)
PAUSE_LAUNCHES = tuple(range(264, 281, 2))
PAUSE_CUTS = (48, 64, 176)
PAUSE_ROWS = 2 * len(PAUSE_LINES) * len(PAUSE_LAUNCHES) * len(PAUSE_CUTS) * 2
HEAD = "magic version count complete flags stride start end bytes page scan code cpu_tap hash".split()
OPEN = 0x006C02EC
VI = (0x13016, 0x1D3800, 320, 1023, 0, 0x03E52239, 525, 3093,
      0x0C150C15, 0, 0x002501FF, 0x000E0204, 512, 1024)
PREFIX = (
    "sequence flags visit visible launch first video_lo video_hi off_line restore_line "
    "h_before h_after control origin epoch beam_lo beam_before beam_after"
).split()
SUFFIX = (
    "dp_before sp_before mi_before refresh_before ai_before pi_si_before "
    "end current status mi ack sp sp_pc refresh beam command_hash guard"
).split()


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing RFB header")
    words = HEADER.unpack_from(raw)
    format_rows = {0x52464231: ROWS, 0x52464232: PAUSE_ROWS}
    count = format_rows.get(words[0])
    if (count is None or words[1:3] != (1, count) or words[3] > count or words[5] != ROW.size
            or len(raw) != HEADER.size + count * ROW.size):
        raise ValueError("Unexpected RFB header or size")
    result = dict(zip(HEAD, words[:14], strict=True), vi=words[14:], rows=[],
                  sha256=sha256(raw).hexdigest())
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i == result["complete"]:
            break
        r = dict(zip(PREFIX, w[:18], strict=True))
        r.update(run=sample(w[18:21]), offer=sample(w[21:24]), echo=sample(w[24:27]))
        r.update(zip(SUFFIX, w[27:44], strict=True))
        r["cuts"] = [dict(current=sample(w[t:t + 3]), mi=sample(w[t + 3:t + 6]))
                     for t in range(44, len(w), 6)]
        result["rows"].append(r)
    return result


def functional(report):
    errors = []
    pause = report["magic"] == 0x52464232
    if report["complete"] != (PAUSE_ROWS if pause else ROWS) or report["flags"]:
        errors.append(["guest", report["complete"], report["flags"]])
    if (report["start"], report["end"], report["page"], report["scan"], report["code"],
            report["cpu_tap"], report["hash"]) != (
            0x1B3800, 0x1B5800, 0x1B4000, 0x1D3800, 0x801A8000, 0x801A81E0, 0x805EA4C5
    ) or report["bytes"] != 8192 or tuple(report["vi"]) != VI:
        errors.append(["layout"])
    launch_steps = PAUSE_LAUNCHES if pause else LAUNCHES
    first_cuts = PAUSE_CUTS if pause else FIRST_CUTS
    beam_lines = PAUSE_LINES if pause else (192,)
    phases = [(line, launch, first) for line in beam_lines for launch in launch_steps for first in first_cuts]
    schedule = [(v, line, launch, first, v ^ j) for v in range(2)
                for line, launch, first in (phases if not v else reversed(phases)) for j in range(2)]
    actual = [(r["visit"], r["beam_after"] & 0x3FE, r["launch"], r["first"], r["visible"])
              for r in report["rows"]]
    if actual != schedule[:report["complete"]]:
        errors.append(["reciprocal schedule"])
    for seq, (r, (_, line, _, _, _)) in enumerate(zip(report["rows"], schedule), 1):
        start, end = report["start"], report["end"]
        expected = OPEN if r["visible"] else 0
        restore_line = r["restore_line"] & 0x3FE
        if (r["sequence"] != seq or r["flags"] or r["h_before"] != expected
                or r["h_after"] != expected or r["origin"] != report["scan"] or r["control"] != VI[0]
                or r["off_line"] & 0x3FE != 518 or 32 <= restore_line < 518
                or signed(r["video_hi"] - r["video_lo"]) < 4096
                or (r["beam_before"] & 0x3FE, r["beam_after"] & 0x3FE) != (line - 2, line)
                or not r["refresh_before"] & 0xFF or not r["refresh"] & 0xFF
                or r["ai_before"] or r["pi_si_before"] or r["sp"] & (DMA | 1) != 1
                or r["sp_before"] & (DMA | 1) != 1 or r["mi_before"] & (MI_DP | 1)
                or r["offer"]["value"] != end or r["echo"]["value"] != end or r["end"] != end
                or r["current"] != end or not r["mi"] & MI_DP or r["ack"] & (MI_DP | 1)
                or r["command_hash"] != report["hash"] or r["guard"] != GUARD):
            errors.append([seq, "guards"])
        prior = start
        for i, c in enumerate(r["cuts"]):
            cur, mi = c["current"], c["mi"]
            if (not prior <= cur["value"] <= end or cur["value"] & 7
                    or min(span(cur), span(mi), signed(mi["lo"] - cur["hi"])) < 0):
                errors.append([seq, i, "cut"])
            prior = cur["value"]
        if pause:
            first = r["cuts"][0]["current"]
            if (signed(r["offer"]["lo"] - r["epoch"]) < r["launch"]
                    or signed(first["lo"] - r["echo"]["hi"]) < 0
                    or signed(first["lo"] - r["epoch"]) < r["launch"] + r["first"]):
                errors.append([seq, "first aperture"])
    return errors


def beam_age(stamp, r):
    return [signed(stamp["lo"] - r["epoch"]), signed(stamp["hi"] - r["beam_lo"])]


def summarize_row(r, start, end):
    offer = r["offer"]
    return dict(sequence=r["sequence"], visit=r["visit"], launch=r["launch"], first=r["first"],
                visible=r["visible"], offer_epoch=[signed(offer[k] - r["epoch"]) for k in ("lo", "hi")],
                offer_beam=beam_age(offer, r), echo=age(r["echo"], offer),
                terminal=bracket_edge(r, "current", lambda value: value == end),
                irq=bracket_edge(r, "mi", lambda value: bool(value & MI_DP)),
                cuts=[dict(cut=i, address=c["current"]["value"], cursor=c["current"]["value"] - start,
                           current=age(c["current"], offer), mi=age(c["mi"], offer),
                           beam_current=beam_age(c["current"], r), raw_mi=c["mi"]["value"])
                      for i, c in enumerate(r["cuts"])])


def pair_rows(rows):
    groups = defaultdict(dict)
    for r in rows:
        groups[r["visit"], r["launch"], r["first"]][r["visible"]] = r
    for k, g in sorted(groups.items()):
        if g.keys() != {0, 1}:
            continue
        closed, visible = g[0], g[1]
        offer = intersection(visible["offer_epoch"], closed["offer_epoch"])
        cuts = []
        for v, c in zip(visible["cuts"], closed["cuts"], strict=True):
            cuts.append(dict(cut=v["cut"], visible=v["cursor"], closed=c["cursor"],
                             current=intersection(v["current"], c["current"]),
                             mi=intersection(v["mi"], c["mi"]),
                             visible_minus_closed=v["cursor"] - c["cursor"]))
        yield dict(key=k, common_offer=offer, common_beam_offer=intersection(
                       visible["offer_beam"], closed["offer_beam"]),
                   visible_sequence=visible["sequence"], closed_sequence=closed["sequence"],
                   terminal_visible_minus_closed=edge_delta(visible["terminal"], closed["terminal"]),
                   irq_visible_minus_closed=edge_delta(visible["irq"], closed["irq"]), cuts=cuts)


def bounds(cuts, window, positive):
    negative = [c[window][0] for c in cuts if not positive(c)]
    seen = [c[window][1] for c in cuts if positive(c)]
    lo, hi = max(negative, default=0), min(seen, default=None)
    return dict(count=[lo, hi], inconsistent=hi is not None and lo > hi,
                negative=len(negative), positive=len(seen))


def milestones(rows, total):
    groups = defaultdict(list)
    for r in rows:
        groups[r["visit"], r["launch"], r["visible"]].extend(r["cuts"])
    thresholds = (8, *range(128, total + 1, 128))
    for k, cuts in sorted(groups.items()):
        values = [dict(cursor=n, **bounds(cuts, "current", lambda c: c["cursor"] >= n))
                  for n in thresholds]
        yield dict(key=k, cursor=values, irq=bounds(cuts, "mi", lambda c: bool(c["raw_mi"] & MI_DP)))


def milestone_deltas(edges):
    groups = defaultdict(dict)
    for r in edges:
        groups[tuple(r["key"][:2])][r["key"][2]] = r
    for k, g in sorted(groups.items()):
        if g.keys() != {0, 1}:
            continue
        closed, visible = g[0], g[1]

        def signed_edge(v, c):
            return None if v["inconsistent"] or c["inconsistent"] else edge_delta(v, c)

        thresholds = [dict(cursor=v["cursor"], visible_minus_closed=signed_edge(v, c))
                      for v, c in zip(visible["cursor"], closed["cursor"], strict=True)]
        yield dict(key=k, cursor=thresholds, irq=signed_edge(visible["irq"], closed["irq"]))


def summarize(report):
    rows = [summarize_row(r, report["start"], report["end"]) for r in report["rows"]]
    if report["magic"] == 0x52464232:
        return summarize_pause(report, rows)
    edges = list(milestones(rows, report["bytes"]))
    return dict(report, rows=rows, comparisons=list(pair_rows(rows)), milestones=edges,
                milestone_deltas=list(milestone_deltas(edges)))


def pause_intersections(a, b):
    return {
        "offer": intersection(a["offer_epoch"], b["offer_epoch"]),
        "beam_offer": intersection(a["offer_beam"], b["offer_beam"]),
        "tap": intersection(a["cuts"][0]["current"], b["cuts"][0]["current"]),
        "beam_tap": intersection(a["cuts"][0]["beam_current"], b["cuts"][0]["beam_current"]),
    }


def pause_pair(reference, comparison, key):
    windows = pause_intersections(reference, comparison)
    a, b = reference["cuts"][0], comparison["cuts"][0]
    return dict(key=key, reference=reference["sequence"], comparison=comparison["sequence"],
                windows=windows, matched=all(window is not None for window in windows.values()),
                same_ri=reference["ri_before"] == comparison["ri_before"],
                cursors=[a["cursor"], b["cursor"]], cursor_delta=b["cursor"] - a["cursor"],
                terminal_delta=edge_delta(comparison["terminal"], reference["terminal"]),
                irq_delta=edge_delta(comparison["irq"], reference["irq"]))


def summarize_pause(report, rows):
    for row, raw in zip(rows, report["rows"], strict=True):
        row.update(line=raw["beam_after"] & 0x3FE, ri_before=raw["refresh_before"])
        # Only cut zero is a one-shot observation at the programmed phase.
        # The remaining reads in the original body independently bracket
        # terminal CURRENT and raw MI.DP, with all words in the raw packet.
        row["cuts"] = row["cuts"][:1]
    by_key = {(r["visit"], r["line"], r["launch"], r["first"], r["visible"]): r for r in rows}
    windows, lines = [], []
    for key, row in sorted(by_key.items()):
        visit, line, launch, first, visible = key
        if not visible and (peer := by_key.get((visit, line, launch, first, 1))):
            windows.append(pause_pair(row, peer, (visit, line, launch, first)))
        if line == PAUSE_LINES[0] and (peer := by_key.get((visit, PAUSE_LINES[1], launch, first, visible))):
            lines.append(pause_pair(row, peer, (visit, launch, first, visible)))
    return dict(report, rows=rows, comparisons=windows, next_line=lines)


def compare_pause(reference, comparison):
    names = ("visit", "line", "launch", "first", "visible")
    peers = {tuple(r[name] for name in names): r for r in comparison["rows"]}
    return [pause_pair(r, peers[key], key) for r in reference["rows"]
            if (key := tuple(r[name] for name in names)) in peers]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="compare RFB2 against the given physical packet")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    issues = functional(report)
    output = summarize(report) if args.summary or args.reference else report
    if args.reference:
        if report["magic"] != 0x52464232:
            parser.error("a reference comparison requires RFB2 captures")
        references = [decode(path.read_bytes()) for path in args.reference]
        if any(ref["magic"] != report["magic"] for ref in references):
            parser.error("a reference packet uses a different scope")
        output["references"] = [dict(sha256=ref["sha256"], visits=compare_pause(summarize(ref), output))
                                for ref in references]
    print(json.dumps(dict(output, errors=issues), indent=2))
    return bool(args.check and issues)


if __name__ == "__main__":
    raise SystemExit(main())
