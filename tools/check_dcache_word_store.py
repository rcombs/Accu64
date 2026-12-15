#!/usr/bin/env python3
"""Decode WVS1 cached word-store spacing and phase-matched Count contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">29I")
ROW = struct.Struct(">38I")
GAPS = (0, 4, 8, 12, 16, 24, 32, 48)
HIT_GAPS = (4, 8, 16, 48)
STATES = ("warm", "clean_near", "clean_far", "dirty_near", "dirty_far")
MAIN = tuple((gap, 0, state) for gap in GAPS for state in (0, 3, 4))
CLEAN = tuple((gap, 0, state) for gap in (0, 48) for state in (1, 2))
HITS = tuple((gap, 3, state) for gap in HIT_GAPS for state in (0, 3, 4))
ARMS = tuple((visible, *case) for visible in range(2) for case in MAIN + CLEAN + HITS)
CLOCKS = ("opening", "first", "eighth", "last_open", "last", "body_close", "ordered")
METRICS = ("first", "eight", "last", "train", "issue", "body", "sync", "total")


def elapsed(end, start):
    return (end - start) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated WVS1 header")
    words = HEADER.unpack_from(raw)
    magic, version, complete, flags, stride, visit_rows, lines, delay = words[:8]
    scan, target, near, far, code, first_pc = words[8:14]
    video, scan_hash = words[14:28], words[28]
    if (magic, version, stride, visit_rows, lines, delay) != (0x57565331, 1, ROW.size, len(ARMS), 64, 512):
        raise ValueError("Invalid WVS1 header")
    if (scan, target, near, far, first_pc - code) != (0x418000, 0x406000, 0x404000, 0x504000, 0x404):
        raise ValueError("Invalid WVS1 placement")
    if complete > 2 * visit_rows or len(raw) != HEADER.size + complete * stride or (complete != 2 * visit_rows and not flags):
        raise ValueError("Invalid WVS1 packet length")
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, gap, hits, state, failure, h_before, h_after, ri_before, ri_after, mi_before, mi_after = row[:12]
        group, cell = divmod(i, visit_rows)
        if (visit != group or (visible, gap, hits, state) != ARMS[-1 - cell if visit else cell] or failure & ~flags):
            raise ValueError(f"Invalid WVS1 visit metadata in row {i}")
        cd, edge_lo, edge_hi, previous, current, dirty, op, first, eight, last_open, last, close, sync, beam, beam_count = row[12:27]
        rows.append(dict(
            visit=visit, visible=bool(visible), gap=gap, hits=hits, state=STATES[state], flags=failure,
            delay=cd, dirty=bool(dirty), h_start=[h_before, h_after], ri=[ri_before, ri_after], mi=[mi_before, mi_after],
            edge=[edge_lo, edge_hi], beam_before=[previous, current], settled_beam=[beam, beam_count],
            opening_age=[elapsed(op, edge_hi), elapsed(op, edge_lo)],
            first_pc=first_pc, last_pc=first_pc + 4 * (63 * (1 + gap) + 3),
            count=dict(zip(CLOCKS, (op, first, eight, last_open, last, close, sync), strict=True)),
            first=elapsed(first, op), eight=elapsed(eight, op), last=elapsed(last, last_open),
            train=elapsed(last, first), issue=elapsed(last, op), body=elapsed(close, op),
            sync=elapsed(sync, close), total=elapsed(sync, op),
            tag_before=row[27:29], tag_after=row[29:31], prepared=row[31:33], evicted=row[33:35],
            prime=row[35], tag_errors=row[36], data_errors=row[37],
        ))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, lines=lines,
                delay=delay, physical=dict(scan=scan, target=target, near=near, far=far),
                code=code, video=video, scan_hash=scan_hash, rows=rows)


def difference(name, a, b):
    lo = max(a["opening_age"][0], b["opening_age"][0])
    hi = min(a["opening_age"][1], b["opening_age"][1])
    return {k: a[k] for k in ("visit", "visible", "gap", "hits", "state")} | dict(
        comparison=name, baseline_gap=b["gap"], matched_age=[lo, hi] if lo <= hi else None,
        **{k: a[k] - b[k] for k in METRICS})


def contrasts(packet):
    index = {(r["visit"], r["visible"], r["gap"], r["hits"], r["state"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, visible, gap, hits, state), row in index.items():
        group = visit, visible, gap, hits
        if hits:
            padded = index.get((visit, visible, gap, 0, state))
            if padded:
                yield difference("same_line_hits_minus_padding", row, padded)
        elif not state.startswith("clean") and gap:
            preceding = index.get((visit, visible, GAPS[GAPS.index(gap) - 1], hits, state))
            if preceding:
                yield difference("additional_issue_slots", row, preceding)

        if state == "dirty_far":
            near = index.get(group + ("dirty_near",))
            if near:
                yield difference("far_minus_near", row, near)

        if state.startswith("dirty"):
            warm = index.get(group + ("warm",))
            if warm:
                yield difference("dirty_minus_warm", row, warm)
            clean = index.get(group + (state.replace("dirty", "clean"),))
            if clean:
                yield difference("dirty_minus_clean", row, clean)

        if visible:
            closed = index.get((visit, False, gap, hits, state))
            if closed:
                yield difference("visible_minus_closed", row, closed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data | {"contrasts": list(contrasts(data))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(data["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
