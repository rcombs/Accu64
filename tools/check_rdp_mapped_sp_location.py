#!/usr/bin/env python3
"""Decode the #1507 mapped NOP SP source-location scope."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_rdp_mapped_sp_phase import OBSERVERS, ROW, diff, matched_apertures, overlap, relative

HEADER = struct.Struct(">24I")
SOURCES = (0x279400, 0x270680, 0x270e80, 0x470680)
PLACEMENTS = ("anchor", "command-row", "near-row", "remote-region")
CUTS = (8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 128, 192, 272)
TAPS = [(cut, observer) for cut in CUTS for observer in ("current", "dram", "status")
        if (cut, observer) != (8, "current")]
ARMS = list(product(range(len(SOURCES)), (False, True), TAPS))
SAMPLES = ("previous_beam", "edge", "release", "first_end", "tap", "after_beam", "full_sync", "dp")


def decode(raw):
    if len(raw) < HEADER.size or raw[:4] != b"MSL1":
        raise ValueError("Invalid MSL1 packet")
    (_, version, ready, flags, completed, count, anchor, start, prefix, end, origin, control,
     vertical, line, launch, followup, *tail) = HEADER.unpack_from(raw)
    sources, (rounds, length, local, end_phase) = tail[:4], tail[4:]
    planned = 2 * len(ARMS)
    if (version != 1 or ready != 1 or completed > count or count > planned
            or len(raw) != HEADER.size + count * ROW.size
            or (anchor, start, prefix, end) != (SOURCES[0], 0x270000, 0x270608, 0x270610)
            or (origin, control, vertical, line, launch, followup) != (0x1aed80, 0x13016, 0x002501ff, 192, 2048, 1024)
            or tuple(sources) != SOURCES or (rounds, length, local, end_phase) != (64, 320, 0x400, 16)):
        raise ValueError("Unexpected MSL1 layout")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, ordinal = divmod(index, len(ARMS))
        place, active, (age, observer) = ARMS[-1 - ordinal if visit else ordinal]
        if (words[0], *words[2:9]) != (index + 1, visit, place, 0, 2 if active else 0,
                                      OBSERVERS.index(observer), end_phase, age):
            raise ValueError(f"Visit {index + 1}: unexpected arm metadata")
        samples = {label: dict(count=list(words[i:i + 2]), value=words[i + 2])
                   for label, i in zip(SAMPLES, range(9, 33, 3), strict=True)}
        pre, terminal = words[33:37], words[37:42]
        mi_before_append, mi_sp, sp_ack, before_append, final, status, dp_ack = words[42:49]
        source = SOURCES[place]
        edge = [samples["previous_beam"]["count"][0], samples["edge"]["count"][1]]
        release, offer, tap = (samples[label]["count"] for label in ("release", "first_end", "tap"))
        value = samples["tap"]["value"]
        append_current = [samples["edge"]["count"][1] + launch + followup, samples["full_sync"]["count"][0]]
        if not words[1]:
            expected = (local + length, source + length, 0xff8, 3, 0) if active else (*pre[:3], 1, rounds)
            if (pre[1:3] != (anchor + 0x208, 0xff8) or pre[3] & 15 != 1
                    or terminal[:3] + (terminal[3] & 15, terminal[4]) != expected
                    or bool(mi_sp & 1) != active or sp_ack & 1 or mi_before_append & 0x20
                    or not samples["dp"]["value"] & 0x20 or dp_ack & 0x20
                    or not start <= before_append <= prefix or before_append % 8
                    or final != end or status & 0x742 or any(words[49:])
                    or samples["release"]["value"] != (1 if active else 2)
                    or samples["first_end"]["value"] != prefix or samples["full_sync"]["value"] != end
                    or tuple(samples[label]["value"] & 0x3fe
                             for label in ("previous_beam", "edge", "after_beam")) != (190, 192, 192)
                    or any(not 0 <= diff(s["count"][1], s["count"][0]) < 100_000 for s in samples.values())):
                raise ValueError(f"Visit {index + 1}: invalid beam, DMA, IRQ or guard witness")
        row = dict(sequence=index + 1, flags=words[1], visit=visit, placement=PLACEMENTS[place],
                   source=source, active=active, planned_age=age, observer=observer, samples=samples,
                   beam_edge=edge, release_after_edge=relative(release, edge),
                   end_after_edge=relative(offer, edge), end_after_release=relative(offer, release),
                   tap_after_edge=relative(tap, edge), tap_after_end=relative(tap, offer),
                   tap_after_release=relative(tap, release),
                   followup_after_release=relative(append_current, release),
                   followup_after_end=relative(append_current, offer),
                   followup_after_edge=relative(append_current, edge),
                   sp_before=pre, terminal_sp=terminal, mi_before_append=mi_before_append,
                   mi_before_sp_ack=mi_sp, mi_after_sp_ack=sp_ack, current_before_append=before_append,
                   terminal_current=final, terminal_status=status, mi_after_dp_ack=dp_ack,
                   source_errors=words[49], payload_errors=words[50], guard_errors=words[51])
        if observer == "current":
            row["progress"] = value - start
        elif observer == "dram":
            row["progress"] = value - source if source <= value <= source + length else None
        else:
            row["busy"] = bool(value & 4)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), planned=planned, completed=completed, failed=flags,
                start=start, prefix_end=prefix, sources=dict(zip(PLACEMENTS, sources, strict=True)), rows=rows)


def transition(rows, predicate, earliest=None):
    """Bound the earliest observed positive using separate scheduled visits."""
    ordered = sorted(rows, key=lambda row: row["tap_after_release"][1])
    first = next((row for row in ordered if predicate(row)), None)
    if first is None:
        return None
    earlier = [row for row in ordered if row["planned_age"] < first["planned_age"] and not predicate(row)
               and all(row[field][0] <= first[field][1] for field in ("tap_after_release", "tap_after_end"))
               and all(overlap(row[field], first[field]) for field in
                       ("release_after_edge", "end_after_edge", "end_after_release"))]
    last = max(earlier, key=lambda row: row["tap_after_release"][0], default=None)
    if last:
        low_release, low_end = last["tap_after_release"][0], last["tap_after_end"][0]
    elif earliest == "release":
        low_release, low_end = 0, -first["end_after_release"][1]
    elif earliest == "end":
        low_release, low_end = first["end_after_release"][0], 0
    else:
        low_release = low_end = None
    return dict(first=first["sequence"], last=last["sequence"] if last else None,
                lower_witness="sample" if last else earliest,
                after_release=[low_release, first["tap_after_release"][1]],
                after_end=[low_end, first["tap_after_end"][1]],
                positive=first.get("progress", first.get("busy")))


def matched_openings(a, b):
    return matched_apertures(a, b) and overlap(a["release_after_edge"], b["release_after_edge"])


def compare(capture, refs=()):
    rows = [row for row in capture["rows"] if not row["flags"]]
    index = {(r["visit"], r["placement"], r["active"], r["planned_age"]): r for r in rows
             if r["observer"] == "current"}
    contrasts, relocations, edges, reference = [], [], [], []
    followup = []
    all_taps = {(r["visit"], r["placement"], r["active"], r["observer"], r["planned_age"]): r for r in rows}
    fields = ("release_after_edge", "end_after_edge", "end_after_release", "followup_after_edge", "followup_after_end")
    for (visit, placement, active, observer, age), row in all_taps.items():
        parked = all_taps.get((visit, placement, False, observer, age))
        if active and parked:
            followup.append(dict(visit=visit, placement=placement, observer=observer, age=age,
                                 rows=[row["sequence"], parked["sequence"]],
                                 matched=all(overlap(row[f], parked[f]) for f in fields),
                                 signed_bytes=row["current_before_append"] - parked["current_before_append"]))
    for (visit, placement, active, age), row in index.items():
        if not active:
            continue
        parked = index.get((visit, placement, False, age))
        old = index.get((visit, "anchor", True, age))
        old_parked = index.get((visit, "anchor", False, age))
        if parked:
            contrasts.append(dict(visit=visit, placement=placement, age=age, rows=[row["sequence"], parked["sequence"]],
                                  signed_bytes=row["progress"] - parked["progress"],
                                  matched=matched_openings(row, parked)))
        if placement != "anchor" and old and old_parked and parked:
            group = (row, parked, old, old_parked)
            phases = ("release_after_edge", "end_after_edge", "end_after_release", "tap_after_edge", "tap_after_end")
            matched = all(max(r[f][0] for r in group) <= min(r[f][1] for r in group) for f in phases)
            relocations.append(dict(visit=visit, placement=placement, age=age, rows=[r["sequence"] for r in group],
                                    matched=matched, signed_bytes=row["progress"] - parked["progress"]
                                    - old["progress"] + old_parked["progress"]))
    for visit, placement, active in product(range(2), PLACEMENTS, (False, True)):
        group = [row for row in rows if (row["visit"], row["placement"], row["active"]) == (visit, placement, active)]
        dp = [row for row in group if row["observer"] == "current"]
        sp = [row for row in group if row["observer"] == "dram"]
        status = [row for row in group if row["observer"] == "status"]
        first = transition(dp, lambda r: r["progress"] > 0, "end")
        second = transition(dp, lambda r: r["progress"] > first["positive"]) if first else None
        edges.append(dict(visit=visit, placement=placement, active=active, first_current=first,
                          next_current=second, first_busy=transition(status, lambda r: r["busy"], "release"),
                          first_source_progress=transition(sp, lambda r: (r["progress"] or 0) > 0, "release")))
    for ref in refs:
        pairs = []
        for prior in ref["rows"]:
            key = prior["visit"], prior["placement"], prior["active"], prior["planned_age"]
            row = index.get(key) if prior["observer"] == "current" and not prior["flags"] else None
            if row:
                pairs.append(dict(key=key, rows=[row["sequence"], prior["sequence"]],
                                  matched=matched_openings(row, prior),
                                  signed_bytes=row["progress"] - prior["progress"]))
        reference.append(dict(sha256=ref["sha256"], current=pairs))
    return dict(active_minus_parked=contrasts, placement_interaction=relocations, first_observations=edges,
                followup_active_minus_parked=followup, against_reference=reference)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="Require all visits and the guest verdict")
    args = parser.parse_args()
    capture = decode(args.packet.read_bytes())
    capture["comparisons"] = compare(capture, [decode(p.read_bytes()) for p in args.reference])
    print(json.dumps(capture, indent=2))
    return int(args.check and (capture["completed"] != capture["planned"] or capture["failed"]))


if __name__ == "__main__":
    raise SystemExit(main())
