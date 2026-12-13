#!/usr/bin/env python3
"""Decode the #1140 BVS1 AA0 scanout crossover."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">28I")
TRIAL = Struct(">131I")
ARMS = ("blend", "bits_clear", "zero_area", "nop")
WINDOWS = ("closed", "visible")
EARLY_TARGETS = (64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768)
METRICS = ("terminal_current", "raw_dp", "dp_after_current")
MI_DP = 0x20


def ticks(end, start):
    return (end - start) & 0xffffffff


def diff(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def intersection(*ranges):
    low = max(r[0] for r in ranges)
    high = min(r[1] for r in ranges)
    return [low, high] if low <= high else None


def snapshot(w):
    return dict(count=w[:2], end=w[2], current=w[3], status=w[4], mi=w[5])


def row_key(row):
    return (row["visit"], row["arm"], row["window"])


def compare(a, b):
    return dict(common_opening=intersection(a["opening"], b["opening"])
                if a["beam"][0] & 0x3fe == b["beam"][0] & 0x3fe else None,
                signed={m: diff(a[m], b[m]) for m in METRICS},
                cuts=[dict(target=x["target"], common_count=intersection(x["count"], y["count"]),
                           signed_cursor=x["current"] - y["current"],
                           mi=(x["mi"], y["mi"]), status=(x["status"], y["status"]))
                      for x, y in zip(a["cuts"], b["cuts"], strict=True)])


def differences(rows):
    lookup = {row_key(r): r for r in rows if r["complete"]}
    pairs = []
    interactions = []
    for visit in range(2):
        for arm in ARMS:
            try:
                closed, visible = (lookup[visit, arm, w] for w in WINDOWS)
            except KeyError:
                continue
            pairs.append(dict(visit=visit, arm=arm, **compare(visible, closed)))
        within = {p["arm"]: p for p in pairs if p["visit"] == visit and p["common_opening"]}
        for lhs, rhs in (("blend", "bits_clear"), ("blend", "nop"), ("bits_clear", "nop"), ("zero_area", "nop")):
            if lhs in within and rhs in within:
                a, b = within[lhs], within[rhs]
                common = intersection(a["common_opening"], b["common_opening"])
                interactions.append(dict(visit=visit, arms=[lhs, rhs], common_opening=common,
                                         signed={m: diff(a["signed"][m], b["signed"][m]) for m in METRICS}))
    return pairs, interactions


def decode(raw):
    if len(raw) != HEADER.size + 16 * TRIAL.size:
        raise ValueError("Wrong BVS1 packet size")
    magic, count, completed, failed, code, scanout, color, depth, command, line, age, *tail = HEADER.unpack_from(raw)
    mode, targets = tail[:14], EARLY_TARGETS + tuple(tail[14:])
    if magic != 0x42565331 or count != 16 or completed > count or mode[0] != 0x13016:
        raise ValueError("Wrong BVS1 header")
    rows, errors = [], []
    for index, w in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, 8)
        arm, window = divmod(slot, 2)
        (sequence, horizontal, command_hash, mi_before, pi, si, sp_after, ai_len_after,
         ai_status_after, h_after, origin_after, v_after) = w[:12]
        l_from, l_end, previous, phase, edge_lo, edge_hi, beam_lo, beam_before, offer_lo, offer_hi, beam_after, beam_hi = w[12:24]
        (arm_raw, flags, start, end, sp, vi, ai_len, ai_status, ack,
         color_hash, depth_hash, first_color, last_color, first_depth, last_depth, color_guard, depth_guard,
         offer_a, offer_b, fetch_a, fetch_b, dp_a, dp_b) = w[24:47]
        cuts = []
        for i, target in enumerate(targets):
            offset = 47 + 6 * i + (6 if i >= len(EARLY_TARGETS) else 0)
            cuts.append(dict(target=target, **snapshot(w[offset:offset + 6])))
        terminal = snapshot(w[107:113])
        complete = bool(fetch_b and dp_b and terminal["current"] == end)
        if sequence:
            if sequence != (slot + 1 if not visit else 16 - slot) or arm_raw != arm:
                errors.append(f"{index}: unexpected reciprocal order")
            if flags:
                errors.append(f"{index}: guest flags {flags:#x}")
            if complete:
                if ((start, end - start, l_from, l_end, horizontal) !=
                        (command, 4304, start, end, 0x006c02ec if window else 0) or offer_a or offer_b != ticks(offer_hi, offer_lo)):
                    errors.append(f"{index}: mapped END or horizontal setup")
                if ((beam_before & 0x3fe, beam_after & 0x3fe, phase & 0x3fe, previous & 0x3fe) !=
                        (line, line, line, line - 2) or (h_after, origin_after, v_after) != (horizontal, scanout, mode[10])):
                    errors.append(f"{index}: beam or video guards")
                if ((sp & 15, sp_after & 15) != (1, 1) or ai_len or ai_len_after or
                        (ai_status | ai_status_after) & 0xc0000000 or (pi | si) & 3 or vi != mode[0] or
                        (mi_before | ack) & MI_DP or not terminal["mi"] & MI_DP):
                    errors.append(f"{index}: device, setup or ACK guards")
        rows.append(dict(visit=visit, arm=ARMS[arm], window=WINDOWS[window], sequence=sequence, horizontal=horizontal,
                         flags=flags, complete=complete, command_hash=command_hash, source=start, end=end,
                         line_edge=[edge_lo, edge_hi], previous=previous, line=phase, beam=(beam_before, beam_after),
                         beam_count=[beam_lo, beam_hi], offer=[offer_lo, offer_hi],
                         opening=[ticks(offer_lo, edge_hi), ticks(offer_hi, edge_lo)],
                         terminal_current=[fetch_a - offer_b, fetch_b - offer_a], raw_dp=[dp_a - offer_b, dp_b - offer_a],
                         dp_after_current=[dp_a - fetch_b, dp_b - fetch_a], cuts=cuts, terminal=terminal,
                         before=dict(sp=sp, ai_len=ai_len, ai_status=ai_status, mi=mi_before, vi=vi),
                         after=dict(sp=sp_after, ai_len=ai_len_after, ai_status=ai_status_after, mi=ack, pi=pi, si=si,
                                    h_start=h_after, origin=origin_after, v_start=v_after),
                         witnesses=dict(color_hash=color_hash, depth_hash=depth_hash, color=(first_color, last_color),
                                        depth=(first_depth, last_depth), guards=(color_guard, depth_guard))))
    pairs, interactions = differences(rows)
    return dict(sha256=sha256(raw).hexdigest(), completed=completed, failed=failed, errors=errors, line=line, age=age,
                addresses=dict(code=code, scanout=scanout, color=color, depth=depth, command=command),
                mode=mode, rows=rows, visible_minus_closed=pairs, interactions=interactions)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true", help="require all guest arms and their guards to pass")
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    d = decode(args.packet.read_bytes())
    for path in args.reference:
        another = decode(path.read_bytes())
        pairs = []
        for a, b in zip(d["rows"], another["rows"], strict=True):
            if a["complete"] and b["complete"]:
                pairs.append(dict(key=row_key(a), **compare(a, b)))
        d.setdefault("references", {})[another["sha256"]] = pairs
    print(json.dumps(d, indent=2))
    return bool(args.check and (d["completed"] != 16 or d["failed"] or d["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
