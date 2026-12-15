#!/usr/bin/env python3
"""Decode SAS1 store admission, beam phase, and the following cold demand."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_dcache_word_store import elapsed

HEADER = struct.Struct(">31I")
ROW = struct.Struct(">59I")
PASS, EMPTY = 0x002501FF, 0x03FF0000
STATES = {0: "warm", 3: "dirty_near", 4: "dirty_far"}
DELAYS = ((512, 704, 800, 912, 1200, 1296, 1408), (288, 352, 448, 544, 672, 768, 864))
CONTROLS = (512, 800, 1408)
SCHEDULE = tuple((gap, delay, state, PASS)
                 for gap, delays in zip((0, 32), DELAYS, strict=True)
                 for delay in delays for state in STATES) + tuple(
    (0, delay, state, EMPTY) for delay in CONTROLS for state in STATES)
METRICS = ("issue", "last_store", "cold_demand", "after_store", "through_sync")


def open_pc(code, gap, line):
    """First SW PC, plus prior SWs, padding, and Count/Cause slots."""
    first_tap = 58
    return code + line * 4 * (1 + gap) + bool(line) * 4 + (
        4 * (2 * (line - first_tap) + 1) if line >= first_tap else 0)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SAS1 header")
    (magic, version, complete, flags, stride, visit_rows, lines, edge_line, scan, target,
     near, far, tail, live, code, first_pc, *video) = HEADER.unpack_from(raw)
    if (magic, version, stride, visit_rows, lines, edge_line) != (0x53415331, 1, ROW.size, len(SCHEDULE), 64, 386):
        raise ValueError("Invalid SAS1 header")
    if (scan, target, near, far, tail, first_pc - code) != (0x418000, 0x406000, 0x404000, 0x504000, 0x406410, 0x404):
        raise ValueError("Invalid SAS1 layout")
    if (len(raw) != HEADER.size + complete * stride or complete > 2 * visit_rows or
            (complete < 2 * visit_rows and not flags)):
        raise ValueError("Invalid SAS1 packet length")

    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, gap, hits, state, errors, h_before, h_after, ri_before, ri_after, mi_before, mi_after = words[:12]
        (delay, edge_lo, edge_hi, previous, current, dirty, opening, first, _, last_open,
         last, _, ordered, beam, beam_count) = words[12:27]
        vertical, ri_window, open_lo, open_beam, open_hi = words[38:43]
        demand_lo, demand_hi, data, tag = words[43:47]
        v, cell = divmod(i, visit_rows)
        expected = SCHEDULE[-1 - cell if v else cell]
        # Aborted visits retain the programmed knobs and whatever timing reached the packet.
        if (visible or hits or visit != v or (gap, delay, state, vertical) != expected or
                dirty != (state != 0) or errors & ~flags):
            raise ValueError(f"Invalid SAS1 visit metadata in row {i}")
        taps = []
        for slot in range(6):
            stamp, cause = words[47 + 2 * slot:49 + 2 * slot]
            taps.append(dict(line=58 + slot, pc=open_pc(first_pc, gap, 58 + slot), issue=stamp, cause=cause,
                             ip2=bool(cause & 0x400), age=[elapsed(stamp, edge_hi), elapsed(stamp, edge_lo)]))
        pre = next((t for t in reversed(taps) if not t["ip2"]), None)
        post = next((t for t in taps if t["ip2"]), None)
        # Cause is sampled after SW. The next opening bounds that sample,
        # or the cold opening bounds it on the final line.
        post_limit = (taps[post["line"] - 57]["issue"] if post["line"] < 63 else demand_lo) if post else None
        ip2_range = [pre["issue"] if pre else None, post_limit] if not errors else [None, None]
        rows.append(dict(
            visit=visit, gap=gap, state=STATES[state], flags=errors, delay=delay, vertical=vertical,
            h_start=[h_before, h_after], mi=[mi_before, mi_after],
            ri=dict(before=ri_before, launch=ri_window, after=ri_after),
            anchor=dict(beam=[previous, current], count=[edge_lo, edge_hi]),
            opening_beam=[open_lo, open_beam, open_hi], closing_beam=[ordered, beam, beam_count],
            opening_age=[elapsed(opening, edge_hi), elapsed(opening, edge_lo)],
            count=dict(opening=opening, first=first, final_open=last_open, final_return=last,
                       demand_open=demand_lo, demand_close=demand_hi, sync=ordered),
            taps=taps, last_pre_ip2=pre["line"] if pre and not errors else None,
            first_post_ip2=post["line"] if post and not errors else None, ip2_count_bounds=ip2_range,
            pre_ip2_store_to_final=elapsed(last, pre["issue"]) if pre and not errors else None,
            final_ip2=post is not None if not errors else None,
            issue=elapsed(last, opening), last_store=elapsed(last, last_open),
            cold_demand=elapsed(demand_hi, demand_lo), after_store=elapsed(demand_hi, last),
            through_sync=elapsed(ordered, opening), demand_value=data ^ 0x27A9, demand_tag=tag,
            tag_before=words[27:29], tag_after=words[29:31], prepared=words[31:33], evicted=words[33:35],
            prime=words[35], tag_errors=words[36], data_errors=words[37],
        ))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, lines=lines, edge_line=edge_line,
                physical=dict(scan=scan, target=target, near=near, far=far, demand=tail),
                cached=dict(live=live, code=code, first_pc=first_pc), video=video[:-1], scan_hash=video[-1], rows=rows)


def difference(name, positive, negative):
    cohort = positive + negative
    row = cohort[0]
    lo = max(r["opening_age"][0] for r in cohort)
    hi = min(r["opening_age"][1] for r in cohort)
    return {k: row[k] for k in ("visit", "gap", "state", "delay", "vertical")} | dict(
        comparison=name, matched_age=[lo, hi] if lo <= hi else None,
        launch_delays=[r["delay"] for r in cohort], ip2_cuts=[[r["last_pre_ip2"], r["first_post_ip2"]] for r in cohort],
        close_beam=[r["closing_beam"][1] for r in cohort],
        **{k: sum(r[k] for r in positive) - sum(r[k] for r in negative) for k in METRICS})


def contrasts(packet):
    index = {(r["visit"], r["gap"], r["delay"], r["state"], r["vertical"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, gap, delay, state, vertical), row in index.items():
        def arm(role=state, window=vertical, age=delay):
            return index.get((visit, gap, age, role, window))

        if state == "dirty_far" and (near := arm(role="dirty_near")):
            yield difference("far_minus_near", [row], [near])
        if state != "warm" and (warm := arm(role="warm")):
            yield difference("dirty_minus_warm", [row], [warm])
        if delay != DELAYS[bool(gap)][0] and (early := arm(age=DELAYS[bool(gap)][0])):
            # Different launch ages are intentional for this contrast.
            yield difference("later_minus_early", [row], [early])
        if vertical == PASS and (empty := arm(window=EMPTY)):
            yield difference("passing_minus_empty", [row], [empty])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet | {"contrasts": list(contrasts(packet))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
