#!/usr/bin/env python3
"""Decode PSS1 register samples, return shifts, and independent VI apertures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">4s16I")
PHASE_REFERENCE = struct.Struct(">5I")
ROWS = {1: struct.Struct(">43I"), 2: struct.Struct(">44I"), 3: struct.Struct(">44I")}
MARKERS = ("none", "SIG0", "inert")
TARGETS = ("local progress", "SP_STATUS", "MI_INTR", "DPC_CLOCK", "VI_CURRENT")
SIG0 = 1 << 7
BANK = 1 << 16


def delta(then, now):
    return (now - then) & 0xffffffff


def difference(active, parked):
    return [active[0] - parked[1], active[1] - parked[0]]


def age(clock, half, edge):
    return [2 * delta(edge[1], clock) + half - 1, 2 * delta(edge[0], clock) + half]


def threshold(old, new):
    if not old or not new:
        return None
    lo, hi = max(old), min(new)
    return [lo, hi] if lo <= hi else None


def launch_overlap(a, b):
    keys = ("release_to_open", "ri_to_release", "prime_to_release")
    return a["ri"][:2] == b["ri"][:2] and all(
        a[key][0] <= b[key][1] and b[key][0] <= a[key][1] for key in keys
    )


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete PSS1 packet")
    (magic, version, stride, count, flags, profile, missing, elapsed, pc, entry, offer, source,
     marker_first, marker_last, vi_min, vi_max, vi_step) = HEADER.unpack_from(raw)
    layout = ROWS.get(version)
    header_size = HEADER.size + (PHASE_REFERENCE.size if version == 3 else 0)
    if magic != b"PSS1" or not layout or stride != layout.size or len(raw) != header_size + count * stride:
        raise ValueError("invalid PSS1 framing")
    phase_reference = None
    if version == 3:
        epoch, origin, *witnesses = PHASE_REFERENCE.unpack_from(raw, HEADER.size)
        phase_reference = dict(epoch=epoch, origin=origin, pi_clocks=witnesses)

    rows = []
    marked = defaultdict(list)
    lines = defaultdict(list)
    pairs = defaultdict(dict)
    for w in layout.iter_unpack(raw[header_size:]):
        active, port, tap, tap_slot, shift, clocks, errors = w[26:33]
        beam, marker, slot, start_status, after_beam = w[38:43]
        shift = shift if shift < 2**31 else shift - 2**32
        if active > 1 or marker >= len(MARKERS) or port >= len(TARGETS):
            raise ValueError("invalid PSS1 visit")
        opened, closed = w[8:10]
        oh, ch = 2 - delta(w[15], opened), delta(closed, w[16]) - 1
        phase, release, ri_edge = w[1], w[6:8], w[2:4]
        row = dict(target=TARGETS[port], phase=phase, active=bool(active), shift=shift,
                   dma_slot=offer + shift, marker=MARKERS[marker], marker_slot=slot if marker else None,
                   tap=tap, tap_after_dma=tap_slot, local=w[37] if tap else None, flags=errors,
                   open=[opened, oh], close=[closed, ch], clocks=clocks, value=w[10],
                   cause=w[11:13], irq=w[13:15], release=release, ri_edge=ri_edge,
                   ri=[w[4], w[5], w[33]], prime=w[21:24],
                   status=[start_status, w[34]], mi=w[36], cursor=w[35], initial_cursor=w[43] if version >= 2 else None,
                   release_to_open=age(opened, oh, release), release_to_close=age(closed, ch, release),
                   ri_to_release=[delta(ri_edge[1], release[0]), delta(ri_edge[0], release[1])],
                   prime_to_release=[delta(w[22], release[0]), delta(w[21], release[1])])
        if port == 4:
            line_edge = w[18:20]
            # Record BANK states and the measured RI-to-line gap. Separate
            # same-line and following-line anchors before matching visits.
            ri_to_vi = delta(ri_edge[1], line_edge[1])
            bank_after = int(bool(w[33] & BANK))
            stratum = ri_to_vi // 1500, bank_after
            row.update(line_edge=line_edge, previous_line=beam, final_line=after_beam,
                       line_open=age(opened, oh, line_edge), line_close=age(closed, ch, line_edge),
                       ri_to_line=ri_to_vi, line_stratum=stratum)
            if not errors:
                lines[shift, stratum, active].append(row)
        if not errors:
            key = port, phase, shift, marker, slot, tap, tap_slot
            pairs[key][active] = row
            if port == 1 and marker == 1:
                marked[phase, shift, active].append(row)
        rows.append(row)

    contrasts = []
    interference = []
    for (port, phase, shift, marker, slot, tap, tap_slot), arms in pairs.items():
        if set(arms) != {0, 1}:
            continue
        parked, live = arms[0], arms[1]
        match = launch_overlap(parked, live)
        if port == 4:
            lo, hi = difference(live["line_open"], parked["line_open"])
            match = (live["line_stratum"] == parked["line_stratum"] and lo <= 0 <= hi and
                     abs(live["ri_to_line"] - parked["ri_to_line"]) <= 96)
        contrasts.append(dict(target=live["target"], phase=phase, shift=shift, marker=MARKERS[marker],
                              marker_slot=slot if marker else None, tap=tap, tap_slot=tap_slot,
                              matched=match, reply_shift=live["clocks"] - parked["clocks"],
                              dry_value=parked["value"], live_value=live["value"],
                              dry_local=parked["local"], live_local=live["local"]))
        without = pairs.get((port, phase, shift, 0, 0, tap, tap_slot)) if marker else None
        if without and 1 in without:
            baseline = without[1]
            interference.append(dict(target=live["target"], phase=phase, shift=shift, marker=MARKERS[marker],
                                     marker_slot=slot, tap_slot=tap_slot, matched=launch_overlap(live, baseline),
                                     marker_minus_no_marker=live["clocks"] - baseline["clocks"],
                                     local_changed=live["local"] != baseline["local"] if tap else None))

    mark_windows = {}
    for key, observations in marked.items():
        # Later programmed signal slots eventually miss the STATUS sample.
        seen = [r["marker_slot"] for r in observations if r["value"] & SIG0]
        unseen = [r["marker_slot"] for r in observations if not r["value"] & SIG0]
        mark_windows[key] = threshold(seen, unseen)

    marker_apertures = []
    absent = []
    for phase, shift, active in mark_windows:
        if active:
            continue
        parked, live = mark_windows[phase, shift, 0], mark_windows.get((phase, shift, 1))
        separation = difference(live, parked) if parked and live else None
        # Three CPU clocks for every two RSP clocks. The endpoints measure
        # equivalent programmed slots and include any marker-path delay.
        marker_apertures.append(dict(phase=phase, shift=shift, parked=parked, live=live,
                                      marker_equivalent_cpu_clocks=[1.5 * t for t in separation] if separation else None))
        if marker_first <= offer + shift <= marker_last:
            absent.append(dict(phase=phase, shift=shift, marker_slot=offer + shift, reason="RD_LEN slot"))

    line_windows = {}
    for key, observations in lines.items():
        prior = [r for r in observations if r["value"] == r["previous_line"]]
        following = [r for r in observations if r["value"] == r["previous_line"] + 2]
        line_windows[key] = dict(
            opening=threshold([r["line_open"][0] for r in prior], [r["line_open"][1] for r in following]),
            closing=threshold([r["line_close"][0] for r in prior], [r["line_close"][1] for r in following]),
            old=len(prior), new=len(following),
            edge_width_count=[min(r["line_edge"][1] - r["line_edge"][0] for r in observations),
                              max(r["line_edge"][1] - r["line_edge"][0] for r in observations)],
        )

    vi_apertures = []
    for (shift, stratum, active), parked in line_windows.items():
        live = line_windows.get((shift, stratum, 1))
        if not active and live:
            # An earlier opening cutoff is consistent with later sampling.
            vi_apertures.append(dict(shift=shift, stratum=stratum, parked=parked, live=live,
                                    sampling_shift=difference(parked["opening"], live["opening"])
                                    if parked["opening"] and live["opening"] else None,
                                    closing_shift=difference(live["closing"], parked["closing"])
                                    if parked["closing"] and live["closing"] else None))

    return dict(version=version, profile=profile, flags=flags, count=count, missing=missing, elapsed_count=elapsed,
                pc=pc, entry=entry, offer_slot=offer, source=source, phase_reference=phase_reference,
                marker_limits=[marker_first, marker_last],
                vi_schedule=[vi_min, vi_max, vi_step], rows=rows, contrasts=contrasts, absent_markers=absent,
                marker_apertures=marker_apertures, marker_interference=interference, vi_apertures=vi_apertures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
