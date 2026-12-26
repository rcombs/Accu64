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
from ram_service_slots import PHASE_CORRECTION, skipped_slots, successor_access
from ros_slot_fit import Clock, compatible_slots
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s36I")
ROW = Struct(">59I")
PLACEMENT = Struct(">29I")
MAP_DIRECTIONS = Struct(">14I")
RELEASE = Struct(">14I14i")
ID, PERIOD, ISSUE = 4004, 2979, 9
EARLY, LATE = -480, 160
OFFSETS = (EARLY, *range(-28, 21, 4), LATE)
ARMS = ("RI_REFRESH", "RI_SELECT", "RI_BANK_STATUS", "VI_CONTROL", "MI_VERSION", "sham")
PORTS = (0xA4700010, 0xA470000C, 0xA470001C, 0xA4400000, 0xA4300004, 0x801A6308)
PADS = (0, 0, 0, 12, 32, 96, 0, 0)
RAM_BASE = 69
TARGETS = (0xA01A6200, 0xA04A6200, 0xA05A6200, 0xA06A6200)
BANK_OFFSETS = (EARLY, -32, -26, -22, -19, -16, -13, -10, -7, -4, -1, 2, 5, 10, 20, LATE)
MARKER_OFFSETS = (EARLY, -27, -22, -20, -18, -16, -14, -12, -10, -8, -6, -4, -2, 0, 4, LATE)
SCORED_MARKER_OFFSETS = (EARLY, -20, -16, -12, -10, -8, -6, -4, -2, 0, 2, 4, 6, 8, 10, LATE)
BANK_ARMS = (ARMS[0], ARMS[3], ARMS[4], ARMS[5], ARMS[3])
SLOTS = ((float("-inf"), -4.5), (-4.5, 0), (0, 1.5), (1.5, 3), (3, 4.5), (4.5, float("inf")))


def ordinal(ticks):
    return (ticks + PERIOD // 2) // PERIOD


def schedule_for(profile, version):
    if version in (2, 3, 4):
        slots = product(range(len(BANK_OFFSETS)), range(2), range(6), range(len(BANK_ARMS)))
        marker_offsets = SCORED_MARKER_OFFSETS if version == 4 else MARKER_OFFSETS
        cells = [(marker_offsets[s] if a == 4 else BANK_OFFSETS[s], b, p, BANK_ARMS[a], a == 4)
                 for s, b, p, a in slots]
        return list(reversed(cells)) if profile & 1 else cells
    cells = [(*cell, False) for cell in product(OFFSETS, range(2), range(6), ARMS)]
    return list(reversed(cells)) if profile == 1 else cells


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != ID or mailbox["raw_magic"] != "RMB1":
            raise ValueError("Expected #4004 RMB1 mailbox")
    (magic, version, profile, count, complete, flags, elapsed, stride, origin,
     code, port_pc, ram_pc, ri, ri_after, select, status, mi, *video) = HEADER.unpack_from(data)
    bank_profile = version in (2, 3, 4)
    schedule = schedule_for(profile, version)
    if (magic, count, stride) != (b"RMB1", len(schedule), ROW.size) or (
        version == 1 and profile >= len(PADS) or bank_profile and not 8 <= profile <= 15
        or version not in (1, 2, 3, 4)
    ):
        raise ValueError("Unexpected RMB1 selection or layout")
    rows_end = HEADER.size + complete * stride
    footer = (PLACEMENT.size if bank_profile else 0) + (MAP_DIRECTIONS.size + RELEASE.size if version >= 3 else 0)
    if complete > count or len(data) != rows_end + footer:
        raise ValueError("Unequal RMB1 packet size and visit count")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("Mailbox and raw parameter disagree")
    runway, short_poll = video[-2:]
    if (runway, short_poll) != (0 if bank_profile else PADS[profile], profile in (1, 6)):
        raise ValueError("Unexpected runway and BANK observer cadence")

    location = release = None
    target = TARGETS[(profile - 8) // 2] if bank_profile else TARGETS[0]
    if bank_profile:
        p = PLACEMENT.unpack_from(data, rows_end)
        location = dict(target=p[0], other=p[1], dirty_bit=p[2], ri=p[3:5], window=p[5:7],
                        prime=p[7], guard=p[8], clean=p[9:12], dirty=p[12:15],
                        cleared=p[15:18], opened=p[18:21], original=p[21:25], expansion=p[25:29])
        if complete and (p[0] != target or p[1] != target ^ 0x800):
            raise ValueError("Unexpected RMB1 placement witness")
        if version >= 3:
            edge = MAP_DIRECTIONS.unpack_from(data, rows_end + PLACEMENT.size)
            fields = ("start", "before_ri", "store", "before_status", "end", "after_ri", "after_status")
            location["direction"] = [dict(zip(fields, edge[i:i + 7], strict=True)) for i in (0, 7)]
            r = RELEASE.unpack_from(data, rows_end + PLACEMENT.size + MAP_DIRECTIONS.size)
            release = dict(marker_train=r[0], marker_holdout=r[1], train=[r[2:5], r[5:8]],
                           holdout=[r[8:11], r[11:14]], period=[2 * PERIOD + v / SCALE for v in r[14:16]],
                           endpoints=[[[v / SCALE for v in r[i:i + 2]] for i in range(a, a + 6, 2)]
                                      for a in (16, 22)])

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:rows_end])):
        offset, bank, phase, arm, marker = schedule[i]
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
        if active and (w[41], w[42], w[43], w[44], difference(w[45], 0), w[47], w[52], w[53]) != (
                origin, phase, PORTS[ARMS.index(arm)], bank * BANK, offset, target, PERIOD, ram_pc - 4 * runway):
            raise ValueError(f"Unexpected visit settings at index {i}")
        if active and not w[51] and (
                phase != (2 * ((stamp[0] - origin) & 0xffffffff) + open_half + ISSUE) % 6
                or 2 * difference(stamp[3], stamp[2]) + close_half - open_half != w[50]
                or 2 * difference(ram[0], stamp[5]) + ram_half - close_half - 3 - runway != w[58]):
            raise ValueError(f"Invalid timing arithmetic at index {i}")
        rows.append(dict(index=i, offset=offset, bank=bank, phase=phase, arm=arm, forecast=forecast,
                         marker=marker, target=target,
                         expected_old=old, shot_bank=bool(w[36] & BANK) if arm == ARMS[0] else None,
                         confirm=w[21:24], confirmed_old=confirm == old, post_slots=slots,
                         next_confirm=w[24:27] if profile == 7 else None,
                         stamp=stamp, halves=[open_half, close_half], prime=w[33:36],
                         pre=pre, post=post, value=w[36], tags=w[37:39], local_edge=[difference(w[48], 0), difference(w[49], 0)],
                         clocks=w[50], errors=w[51], complete=active, gap=issue_gap,
                         ram=ram, ram_half=ram_half, ram_word=w[57], ram_clocks=w[58],
                         ram_phase=(phase + issue_gap) % 6,
                         excess=w[50] - (25 + (phase % 3 == 1)) if arm in ARMS[:4] else None))
    return dict(version=version, placement=location, release=release, profile=profile, count=count,
                complete=complete, flags=flags, elapsed=elapsed,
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


def register_stamp(row, base):
    """Return the opportunity ordinal and corrected stamp relative to nominal period."""
    nominal = 16 * PERIOD + 3
    line = (16 * difference(row["forecast"], base) + nominal // 2) // nominal
    phase = row["phase"] % 3
    stamp = (4 * (difference(row["stamp"][0], base) - line * PERIOD)
             + 2 * (row["halves"][0] + ISSUE) - PHASE_CORRECTION[phase])
    return line, stamp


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
    separate_markers = any(r.get("marker") for r in rows)
    vi = [r for r in rows if r.get("marker") or (not separate_markers and r["arm"] == "VI_CONTROL")]
    min_rate, max_rate = fit["period_count"]
    # Include the gaps between the fixed-point reference candidates.
    low = 2 * (min_rate - PERIOD) - 1 / SCALE
    high = 2 * (max_rate - PERIOD) + 1 / SCALE

    def position(row):
        line, stamp = register_stamp(row, base)
        return line, stamp / 2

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


def service_clock(rows, base):
    """Refine the VI-only phase reference with unambiguous register returns."""
    register, vi = [], []
    for row in rows:
        arm = row["arm"]
        if arm not in ARMS[:4] or "cutoff_age" not in row:
            continue
        next_bit = row["shot_bank"] != row["expected_old"] if arm == "RI_REFRESH" else None
        slots = compatible_slots(row["phase"] % 3, row["excess"], next_bit)
        lo, hi = row["cutoff_age"]
        eligible = [(a, b) for a, b in slots if (a is None or a < 2 * hi) and (b is None or 2 * lo < b)]
        if len(eligible) != 1:
            continue
        a, b = eligible[0]
        line, stamp = register_stamp(row, base)
        bound = (line, stamp - b if b is not None else None, stamp - a if a is not None else None)
        register.append(bound)
        if arm == "VI_CONTROL":
            vi.append(bound)
    try:
        return Clock(register), "resolved register returns", len(register)
    except ValueError:
        return Clock(vi), "resolved VI_CONTROL returns", len(vi)


def score_service(rows, read_ram):
    if not rows:
        return dict(error="No usable RMB1 visits")
    base = rows[0]["pre"][0][0]
    try:
        clock, reference, count = service_clock(rows, base)
    except ValueError as error:
        return dict(error=str(error))

    counts = Counter()
    mismatches = []
    for row in rows:
        line, stamp = register_stamp(row, base)
        age = clock.age(stamp, line)
        new_bank = int(not row["expected_old"])
        slots = skipped_slots(row["ram_clocks"], row["ram_phase"], RAM_BASE) if read_ram else None
        reason = None
        if read_ram and slots is None:
            result, reason = "contradiction", "RAM return cannot encode an integer slot count"
        else:
            result = successor_access(age, row["arm"], new_bank, row["gap"], row["phase"],
                                      row["ram_phase"], row["confirmed_old"], slots)
            if result == "contradiction":
                reason = "BANK confirmation and service are incompatible at the fitted issue age"
        score = dict(verdict=result, skipped_slots=slots, register_age_half_cpu=list(map(float, age)))
        row["ram_service"] = score
        counts[result] += 1
        if reason:
            mismatches.append(dict(index=row["index"], arm=row["arm"], bank=new_bank,
                                   phase=row["phase"], ram_phase=row["ram_phase"], gap=row["gap"],
                                   clocks=row["ram_clocks"], retained=row["confirmed_old"],
                                   reason=reason, **score))
    return dict(reference=reference, constraints=count, clock=clock.report(),
                counts=dict(counts), mismatches=mismatches)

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


def release_models(rows):
    """Use marker-derived age, then compare held-out RAM return constraints."""
    controls, precedents = defaultdict(list), defaultdict(list)
    for row in rows:
        if row["marker"] or row["confirmed_old"] or "cutoff_age" not in row:
            continue
        a, b = row["cutoff_age"]
        correction = (0, -0.5, 0.5)[row["phase"] % 3]
        opening = [x + correction + row["gap"] for x in (a, b)]
        row["ram_cutoff_age"] = opening
        if opening[0] < 8 or opening[1] > 72:
            continue
        ending = [x + row["ram_clocks"] for x in opening]
        residue = (row["ram_phase"] + row["ram_clocks"]) % 3
        key = row["expected_old"], residue
        row["release_observation"] = ending
        if row["arm"] in ("MI_VERSION", "sham"):
            # A CPU return can resolve either side of one RCP slot.
            bounds = ending[0] - 0.75, ending[1] + 0.75
            controls[key].append((row["index"], bounds, row["index"] // len(BANK_ARMS) % 5 == 4))
        else:
            # Only report a signed slot contrast when the entire
            # independent aperture lies within that preceding RCP slot.
            slot = int(a // 1.5)
            if -7 <= slot <= -3 and b < 1.5 * (slot + 1):
                precedents[key].append((row, slot, ending))

    def intersect(constraints):
        if not constraints:
            return None
        lo, hi = max(a for a, _ in constraints), min(b for _, b in constraints)
        return [lo, hi] if lo <= hi else None

    results, by_key = [], {}
    for (old, residue), values in sorted(controls.items()):
        training = [span for _, span, held in values if not held]
        holdouts = [(index, span) for index, span, held in values if held]
        train = intersect(training)
        both = intersect(training + [span for _, span in holdouts])
        incompatible = [index for index, span in holdouts
                        if not train or not intersect([train, span])]
        model = dict(expected_old=old, return_residue=residue, training=len(training),
                     holdouts=len(holdouts), training_release=train, release=both,
                     incompatible=incompatible, verified=bool(holdouts and both and not incompatible))
        results.append(model)
        by_key[old, residue] = model

    contrasts, register_slots = [], []
    for residue in (0, 2):
        a = by_key.get((False, residue), {}).get("release")
        b = by_key.get((True, residue), {}).get("release")
        if a and b:
            contrasts.append(dict(return_residue=residue, rise_minus_fall=[a[0] - b[1], a[1] - b[0]]))
    for key, samples in precedents.items():
        model = by_key.get(key, {}).get("release")
        if not model:
            continue
        for row, slot, ending in samples:
            delta = [ending[0] - model[1], ending[1] - model[0]]
            register_slots.append(dict(row=row["index"], expected_old=key[0], return_residue=key[1],
                                       arm=row["arm"], preceding_slot=slot, delta=delta))
    return dict(models=results, rise_minus_fall=contrasts, register_slots=register_slots)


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
    releases = release_models(rows) if packet["placement"] else None
    return dict(fit=fit, release=releases, quiet=[dict(offset=o, arm=a, phase=p, clocks=sorted(values))
                               for (o, a, p), values in sorted(quiet.items())],
                classes=[dict(arm=a, direction=d, slot=s, counts=[(e, b, n) for (e, b), n in c.items()])
                         for (a, d, s), c in sorted(groups.items())],
                matched_old_plus_three=pairs)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path, help="retain decoded timestamps and all opportunity intervals")
    cli.add_argument("--check", action="store_true",
                     help="require the ROM verdict, neighbor fit and individual BANK/RAM service slots")
    args = cli.parse_args()
    packet = decode(args.capture.read_bytes())
    packet["summary"] = summarize(packet)
    fit = packet["summary"]["fit"]
    print(f'RMB1 profile {packet["profile"]}: {packet["complete"]}/{packet["count"]}, flags {packet["flags"]:#x}')
    print(f'BANK reference {json.dumps(fit)}')
    print("VI-matched old-slot RAM contrasts", dict(Counter(
        x["ri_minus_vi"] for x in packet["summary"]["matched_old_plus_three"])))
    service = None
    if packet["profile"] <= 7:
        rows = [row for row in packet["rows"] if row["complete"] and not row["errors"]]
        service = score_service(rows, 2 <= packet["profile"] <= 5)
        packet["summary"]["ram_service"] = service
        print(f'RMB1 service slots {json.dumps(service.get("counts", {}))}')
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check:
        result = packet["mailbox"]["result"] if packet["mailbox"] else None
        if (packet["flags"] or packet["complete"] != packet["count"] or not fit
                or fit["holdout_mismatches"] or any(not r["complete"] or r["errors"] for r in packet["rows"])
                or (result and (packet["mailbox"]["status"] or result[0] != 8 or not result[2] <= result[1] <= result[3]))):
            cli.exit(1, "RMB1 scope or held-out BANK projection failed\n")
        if service is not None:
            if "error" in service:
                cli.exit(1, f'RMB1 service cutoff unavailable: {service["error"]}\n')
            if service["mismatches"]:
                mismatch = service["mismatches"][0]
                cli.exit(1, f"RMB1 service contradiction at row {mismatch['index']}"
                         f" ({mismatch['arm']}, BANK {mismatch['bank']}, phase {mismatch['ram_phase']})\n")


if __name__ == "__main__":
    main()
