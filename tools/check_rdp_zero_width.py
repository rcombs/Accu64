#!/usr/bin/env python3
"""Decode #1140 ZWE1 and compare END-relative intervals within a beam phase."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_compare_scanout import MI_DP, diff, intersection, snapshot, ticks

HEADER = Struct(">28I")
TRIAL = Struct(">48I")
HEIGHTS = (16, 64, 108)
ARMS = ("zero", "covered", "nop", "zero_compare_off")
WINDOWS = ("closed", "visible")
METRICS = ("terminal_current", "raw_dp", "dp_after_current")
PER_VISIT = len(HEIGHTS) * len(ARMS) * len(WINDOWS)
VISITS = 2


def pairs(rows):
    lookup = {(r["visit"], r["height"], r["arm"], r["window"]): r for r in rows if r["complete"]}
    results = []

    def add(kind, a_key, b_key):
        if a_key not in lookup or b_key not in lookup:
            return
        a, b = lookup[a_key], lookup[b_key]
        opening = intersection(a["opening"], b["opening"])
        results.append(dict(kind=kind, lhs=a_key, rhs=b_key, common_opening=opening,
                            signed={m: diff(a[m], b[m]) for m in METRICS} if opening else None))

    for v in range(VISITS):
        for h in HEIGHTS:
            for arm in ARMS:
                add("visible_minus_closed", (v, h, arm, "visible"), (v, h, arm, "closed"))
            for window in WINDOWS:
                for arm in ("zero", "covered"):
                    add("draw_minus_nop", (v, h, arm, window), (v, h, "nop", window))
                add("compare_on_minus_off", (v, h, "zero", window), (v, h, "zero_compare_off", window))
        for h0, h1 in zip(HEIGHTS, HEIGHTS[1:]):
            for arm in ARMS:
                for window in WINDOWS:
                    add("tall_minus_short", (v, h1, arm, window), (v, h0, arm, window))
    return results


def decode(raw):
    if len(raw) != HEADER.size + VISITS * PER_VISIT * TRIAL.size:
        raise ValueError("Wrong ZWE1 packet size")
    (magic, count, completed, failed, launch_pc, color, depth, command, line, age,
     surface_rows, width, draws, list_bytes, *mode) = HEADER.unpack_from(raw)
    if (magic, count, draws, list_bytes, surface_rows, width, mode[0]) != (
            0x5a574531, VISITS * PER_VISIT, 24, 4304, 126, 16, 0x13016) or completed > count:
        raise ValueError("Wrong ZWE1 header")
    rows, errors = [], []
    for i, words in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, PER_VISIT)
        h, slot_arm = divmod(slot, len(ARMS) * len(WINDOWS))
        arm, window = divmod(slot_arm, len(WINDOWS))
        sequence, height, arm_raw, horizontal, flags, command_hash = words[:6]
        (start, end, previous, beam, edge_lo, edge_hi, beam_lo, beam_before, offer_lo,
         offer_hi, beam_after, beam_hi, fetch_lo, fetch_hi, dp_lo, dp_hi) = words[6:22]
        terminal = snapshot(words[22:28])
        (vi, sp, ai_len, ai_status, pi, si, mi_before, h_after, origin, v_after,
         settled_beam, ack, color_hash, depth_hash, c0, c1, z0, z1, g0, g1) = words[28:]
        complete = bool(sequence and fetch_hi and dp_hi and terminal["current"] == end)
        offer_width = ticks(offer_hi, offer_lo)
        opening = [ticks(offer_lo, edge_hi), ticks(offer_hi, edge_lo)]
        if sequence:
            expected_sequence = i + 1 if not visit else VISITS * PER_VISIT - slot
            if (sequence, height, arm_raw) != (expected_sequence, HEIGHTS[h], arm):
                errors.append(f"{i}: reciprocal order")
            if flags:
                errors.append(f"{i}: guest flags {flags:#x}")
        if complete:
            if (start, end, horizontal) != (command, command + list_bytes, 0x006c02ec if window else 0):
                errors.append(f"{i}: command range or horizontal setup")
            if tuple(x & 0x3fe for x in (previous, beam, beam_before, beam_after)) != (
                    line - 2, line, line, line):
                errors.append(f"{i}: launch beam")
            if ((vi, h_after, origin, v_after) != (mode[0], horizontal, mode[1], mode[10]) or
                    sp & 15 != 1 or ai_len or ai_status & 0xc0000000 or (pi | si) & 3 or
                    (mi_before | ack) & MI_DP or not terminal["mi"] & MI_DP):
                errors.append(f"{i}: video, quiet devices or ACK")
            if (min(fetch_hi - fetch_lo, dp_hi - dp_lo) < 0 or dp_hi < fetch_lo or
                    terminal["end"] != end or terminal["count"][0] < max(fetch_hi, dp_hi)):
                errors.append(f"{i}: endpoint brackets")
        rows.append(dict(visit=visit, height=HEIGHTS[h], arm=ARMS[arm], window=WINDOWS[window],
                         sequence=sequence, flags=flags, complete=complete, horizontal=horizontal,
                         command_hash=command_hash, source=start, end=end, edge=[edge_lo, edge_hi],
                         opening=opening, offer=[offer_lo, offer_hi], beam_count=[beam_lo, beam_hi],
                         beam=[previous, beam, beam_before, beam_after, settled_beam],
                         terminal_current=[fetch_lo - offer_width, fetch_hi],
                         raw_dp=[dp_lo - offer_width, dp_hi], dp_after_current=[dp_lo - fetch_hi, dp_hi - fetch_lo],
                         terminal=terminal, devices=dict(vi=vi, sp=sp, ai_len=ai_len, ai_status=ai_status,
                                                        pi=pi, si=si, mi_before=mi_before, ack=ack),
                         video_echo=[h_after, origin, v_after],
                         witnesses=dict(color_hash=color_hash, depth_hash=depth_hash, color=[c0, c1],
                                        depth=[z0, z1], guards=[g0, g1])))
    if sum(r["complete"] for r in rows) != completed:
        errors.append("completed row count")
    return dict(sha256=sha256(raw).hexdigest(), complete=completed, flags=failed, errors=errors,
                addresses=dict(launcher=launch_pc, color=color, depth=depth, command=command),
                mode=mode, line=line, age=age, rows=rows, paired=pairs(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the guest verdict and phase-matched pairs")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["complete"] != VISITS * PER_VISIT or data["flags"] or data["errors"] or
                                any(r["common_opening"] is None for r in data["paired"])))


if __name__ == "__main__":
    raise SystemExit(main())
