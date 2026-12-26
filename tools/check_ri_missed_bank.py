#!/usr/bin/env python3
"""Decode RMB1 register returns, independent BANK witnesses and RAM service."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_ri_collision import BANK, difference
from check_ri_own_strobe import project, SCALE
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s36I")
ROW = Struct(">59I")
ID, PERIOD, ISSUE = 4004, 2979, 9
EARLY, LATE = -480, 160
OFFSETS = (EARLY, *range(-28, 21, 4), LATE)
ARMS = ("RI_REFRESH", "RI_SELECT", "RI_BANK_STATUS", "VI_CONTROL", "MI_VERSION", "sham")
PORTS = (0xA4700010, 0xA470000C, 0xA470001C, 0xA4400000, 0xA4300004, 0x801A6308)
PADS = (0, 0, 0, 12, 32, 96, 0, 0)
SLOTS = ((float("-inf"), -4.5), (-4.5, 0), (0, 1.5), (1.5, 3), (3, 4.5), (4.5, float("inf")))


def ordinal(ticks):
    return (ticks + PERIOD // 2) // PERIOD


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != ID or mailbox["raw_magic"] != "RMB1":
            raise ValueError("Expected #4004 RMB1 mailbox")
    (magic, version, profile, count, complete, flags, elapsed, stride, origin,
     code, port_pc, ram_pc, ri, ri_after, select, status, mi, *video) = HEADER.unpack_from(data)
    schedule = list(product(OFFSETS, range(2), range(6), ARMS))
    if (magic, version, count, stride) != (b"RMB1", 1, len(schedule), ROW.size) or profile >= len(PADS):
        raise ValueError("Unexpected RMB1 selection or layout")
    if complete > count or len(data) != HEADER.size + complete * stride:
        raise ValueError("Unequal RMB1 packet size and visit count")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("Mailbox and raw parameter disagree")
    if profile == 1:
        schedule.reverse()
    runway, short_poll = video[-2:]
    if (runway, short_poll) != (PADS[profile], profile in (1, 6)):
        raise ValueError("Unexpected runway and BANK observer cadence")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        offset, bank, phase, arm = schedule[i]
        pre = [w[o:o + 3] for o in range(0, 12, 3)]
        post = [w[o:o + 3] for o in range(12, 21, 3)]
        forecast = w[39]
        stamp, ram = w[27:33], w[54:57]
        open_half, close_half = difference(stamp[1], stamp[0]) - 1, difference(stamp[4], stamp[3]) - 1
        ram_half = difference(ram[1], ram[0]) - 1
        issue_gap = w[50] + 8 + runway
        old, confirm = bool(pre[3][1] & BANK), bool(w[22] & BANK)
        slots = [ordinal(difference(e[2], forecast)) for e in post]
        active = bool(w[40])
        if active and (w[41], w[42], w[43], w[44], difference(w[45], 0), w[52], w[53]) != (
                origin, phase, PORTS[ARMS.index(arm)], bank * BANK, offset, PERIOD, ram_pc - 4 * runway):
            raise ValueError(f"Unexpected visit settings at index {i}")
        if active and not w[51] and (
                phase != (2 * ((stamp[0] - origin) & 0xffffffff) + open_half + ISSUE) % 6
                or 2 * difference(stamp[3], stamp[2]) + close_half - open_half != w[50]
                or 2 * difference(ram[0], stamp[5]) + ram_half - close_half - 3 - runway != w[58]):
            raise ValueError(f"Invalid timing arithmetic at index {i}")
        rows.append(dict(index=i, offset=offset, bank=bank, phase=phase, arm=arm, forecast=forecast,
                         expected_old=old, shot_bank=bool(w[36] & BANK) if arm == ARMS[0] else None,
                         confirm=w[21:24], confirmed_old=confirm == old, post_slots=slots,
                         next_confirm=w[24:27] if profile == 7 else None,
                         stamp=stamp, halves=[open_half, close_half], prime=w[33:36],
                         pre=pre, post=post, value=w[36], tags=w[37:39], local_edge=[difference(w[48], 0), difference(w[49], 0)],
                         clocks=w[50], errors=w[51], complete=active, gap=issue_gap,
                         ram=ram, ram_half=ram_half, ram_word=w[57], ram_clocks=w[58],
                         ram_phase=(phase + issue_gap) % 6,
                         excess=w[50] - (25 + (phase % 3 == 1)) if arm in ARMS[:4] else None))
    return dict(profile=profile, count=count, complete=complete, flags=flags, elapsed=elapsed,
                origin=origin, code=code, port_pc=port_pc, ram_pc=ram_pc, ri=[ri, ri_after],
                select=select, initial_bank_status=status, mi=mi, active_video=video[:6],
                saved_video=video[6:12], restored_video=video[12:18], runway=runway,
                short_poll=bool(short_poll), mailbox=mailbox, rows=rows)


def legal_intervals(cost, residue):
    costs = (0, 3, 4 + (residue == 0), 3, 1 + (residue == 0), 0)
    return [slot for slot, expected in zip(SLOTS, costs, strict=True) if expected == cost]


def clip(polygon, line, cut, keep_lower):
    """Intersect the drift/epoch polygon with one linear age constraint."""
    if not polygon:
        return []
    out = []
    prev = polygon[-1]
    prev_value = prev[0] * line + prev[1] - cut
    for point in polygon:
        value = point[0] * line + point[1] - cut
        prev_inside = (prev_value <= 0 if keep_lower else prev_value >= 0)
        inside = (value <= 0 if keep_lower else value >= 0)
        if prev_inside != inside:
            t = prev_value / (prev_value - value)
            out.append(tuple(a + t * (b - a) for a, b in zip(prev, point, strict=True)))
        if inside:
            out.append(point)
        prev, prev_value = point, value
    return out


def classify(rows):
    """Fit neighboring BANK brackets, then use VI_CONTROL to locate the six slots."""
    if not rows:
        return None
    # A transition in the target opportunity is itself evidence. Keep it
    # out of the reference fit, just as the timed reads are kept out.
    neighbors = [dict(r, post=[p for n, p in zip(r["post_slots"], r["post"], strict=True) if n > 0])
                 for r in rows]
    fit = project(neighbors, PERIOD)
    if not fit:
        return None
    base = rows[0]["pre"][0][0]
    vi = [r for r in rows if r["arm"] == "VI_CONTROL"]
    min_rate, max_rate = fit["period_count"]
    # Include the gaps between the fixed-point reference candidates.
    low = 2 * (min_rate - PERIOD) - 1 / SCALE
    high = 2 * (max_rate - PERIOD) + 1 / SCALE

    def position(row):
        nominal = 16 * PERIOD + 3
        n = (16 * difference(row["forecast"], base) + nominal // 2) // nominal
        phase = row["phase"] % 3
        return n, (2 * (difference(row["stamp"][0], base) - n * PERIOD) + row["halves"][0] + ISSUE
                   + 0.5 * ((phase == 1) - (phase == 2)))

    def solve(visits):
        constraints = [(*position(r), legal_intervals(r["excess"], r["phase"] % 3)) for r in visits]
        bounded = next((x for x in constraints if all(abs(v) != float("inf") for span in x[2] for v in span)
                        and x[2]), None)
        if bounded is None:
            return []
        line, stamp, spans = bounded
        lower = min(stamp - line * d - b for d in (low, high) for _, b in spans)
        upper = max(stamp - line * d - a for d in (low, high) for a, _ in spans)
        feasible = [[(low, lower), (high, lower), (high, upper), (low, upper)]]
        for line, stamp, spans in sorted(constraints, key=lambda x: len(x[2])):
            next_fit = []
            for prior in feasible:
                for lo, hi in spans:
                    shape = prior
                    if hi != float("inf"):
                        shape = clip(shape, line, stamp - hi, keep_lower=False)
                    if lo != float("-inf"):
                        shape = clip(shape, line, stamp - lo, keep_lower=True)
                    if shape:
                        next_fit.append(shape)
            feasible = next_fit
            if not feasible:
                break
        return feasible

    training = [r for j, r in enumerate(vi) if j % 5 != 4]
    phase_fit = solve(training)
    fits_all = solve(vi)
    fit["vi_train"], fit["vi_holdout"] = len(training), len(vi) - len(training)
    fit["vi_fit_train"], fit["vi_fit_all"] = len(phase_fit), len(fits_all)
    for r, neighbor in zip(rows, neighbors, strict=True):
        r["opportunity_age"] = neighbor.get("folded_age")
        if not fits_all:
            continue
        line, stamp = position(r)
        ages = []
        for shape in fits_all:
            points = [stamp - line * drift - epoch for drift, epoch in shape]
            ages.append((min(points), max(points)))
        r["cutoff_age"] = [min(a for a, _ in ages), max(b for _, b in ages)]
        r["slots"] = [i for i, (lo, hi) in enumerate(SLOTS) if any(a < hi and lo < b for a, b in ages)]
        r["old_slots"] = [i for i, lo in enumerate((-4.5, -3, -1.5))
                          if any(a < lo + 1.5 and lo < b for a, b in ages)]
    return fit

def late_outcome(row):
    if not row["confirmed_old"]:
        return "advanced"
    if row["post_slots"][0] == 0:
        return "delayed within opportunity"
    if row["next_confirm"]:
        if bool(row["next_confirm"][1] & BANK) != row["expected_old"]:
            return "changed by next opportunity confirmation"
        return "old across both confirmations"
    return f'old at confirmation, next change +{row["post_slots"][0]} opportunities'


def summarize(packet):
    rows = [r for r in packet["rows"] if r["complete"] and not r["errors"]]
    fit = classify(rows)
    groups = defaultdict(Counter)
    quiet = defaultdict(set)
    vi_controls = defaultdict(list)
    for row in rows:
        direction = "fall" if row["expected_old"] else "rise"
        if row["offset"] in (EARLY, LATE):
            quiet[row["offset"], row["arm"], row["ram_phase"]].add((row["clocks"], row["ram_clocks"]))
        slot = row.get("slots", [])
        region = str(slot[0]) if len(slot) == 1 else "ambiguous"
        groups[row["arm"], direction, region][(row["excess"], late_outcome(row))] += 1
        if row["arm"] == "VI_CONTROL" and not row["confirmed_old"] and row["excess"] == 3 and slot == [1]:
            if len(row["old_slots"]) == 1:
                vi_controls[direction, row["phase"], row["old_slots"][0]].append(row)
    pairs = []
    if 2 <= packet["profile"] <= 5:
        for row in rows:
            if (row["arm"] not in ARMS[:3] or row["excess"] != 3
                    or row.get("slots") != [1] or len(row["old_slots"]) != 1 or not row["confirmed_old"]):
                continue
            direction = "fall" if row["expected_old"] else "rise"
            slot = row["old_slots"][0]
            for control in vi_controls[direction, row["phase"], slot]:
                a, b = row["cutoff_age"], control["cutoff_age"]
                pairs.append(dict(ri=row["index"], vi=control["index"], arm=row["arm"], old_slot=slot,
                                  direction=direction, ram_phase=row["ram_phase"], gap=row["gap"],
                                  age_overlap=max(a[0], b[0]) < min(a[1], b[1]),
                                  ri_clocks=row["ram_clocks"], vi_clocks=control["ram_clocks"],
                                  ri_minus_vi=row["ram_clocks"] - control["ram_clocks"]))
    return dict(fit=fit, quiet=[dict(offset=o, arm=a, phase=p, clocks=sorted(values))
                               for (o, a, p), values in sorted(quiet.items())],
                classes=[dict(arm=a, direction=d, slot=s, counts=[(e, b, n) for (e, b), n in c.items()])
                         for (a, d, s), c in sorted(groups.items())],
                matched_old_plus_three=pairs)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path, help="retain decoded timestamps and all opportunity intervals")
    cli.add_argument("--check", action="store_true", help="require the complete ROM verdict and neighbor fit")
    args = cli.parse_args()
    packet = decode(args.capture.read_bytes())
    packet["summary"] = summarize(packet)
    fit = packet["summary"]["fit"]
    print(f'RMB1 profile {packet["profile"]}: {packet["complete"]}/{packet["count"]}, flags {packet["flags"]:#x}')
    print(f'BANK reference {json.dumps(fit)}')
    print("VI-matched old-slot RAM contrasts", dict(Counter(
        x["ri_minus_vi"] for x in packet["summary"]["matched_old_plus_three"])))
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check:
        result = packet["mailbox"]["result"] if packet["mailbox"] else None
        if (packet["flags"] or packet["complete"] != packet["count"] or not fit
                or fit["holdout_mismatches"]
                or (result and (result[0] != 8 or not result[2] <= result[1] <= result[3]))):
            raise SystemExit(1)


if __name__ == "__main__":
    main()
