#!/usr/bin/env python3
"""Decode SLT1 and test whether the fetch-only rule transfers to mixed trains."""
import argparse
from collections import Counter, defaultdict
from fractions import Fraction
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct
import sys

import check_ifetch_sp_slip as slp
from check_ifetch_sp_local_strobe import constraint, delta
from check_ifetch_sp_pause_aperture import LAUNCH_BIAS, RI_BANK, predict_excess
from ros_slot_fit import Clock

PROFILES = range(0x148, 0x150)
MIXED_RETURN_PROFILES = range(0x160, 0x166)
PAIRED_OPPORTUNITY_PROFILES = range(0x176, 0x17E)
PAIRED_CADENCES = (3093, 3091, 3095, 3093)
PAIRED_STEPS = 16
# Eight entry words, eleven 32-word pairs, ten tail words and two guards.
IMAGE_WORDS = 8 + 11 * 32 + 10
CLOCK_OFFSET = slp.HEADER.size + slp.META.size + (IMAGE_WORDS + 2 + 8) * 4
ROWS_OFFSET = CLOCK_OFFSET + slp.GROUP.size + slp.MARKERS * slp.MARK.size
EXTRA = Struct(">6Ii")
STRIDE = slp.ROW_SIZE + slp.EXTRA.size + EXTRA.size
PAIRED_STRIDE = STRIDE + 2 * slp.MARK.size


def decode(data, include_markers=False):
    box, data = slp.decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < ROWS_OFFSET:
        raise ValueError("Truncated SLT1 packet")
    magic, version, profile, flags, _, elapsed, *restored = slp.HEADER.unpack_from(data)
    if magic != 0x534C5431 or not (version == 1 and profile in PROFILES or
                                    version == 2 and profile in MIXED_RETURN_PROFILES or
                                    version == 3 and profile in PAIRED_OPPORTUNITY_PROFILES):
        raise ValueError("Incorrect SLT1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (slp.ID, profile, "SLT1"):
        raise ValueError("Incorrect SLT1 mailbox")
    complete, expected, stride, restored_bytes, saved = slp.META.unpack_from(data, slp.HEADER.size)
    valid_stride = stride == STRIDE or (version == 3 and stride == PAIRED_STRIDE)
    if not valid_stride or complete > expected or ROWS_OFFSET + complete * stride != len(data):
        raise ValueError("Incorrect SLT1 row count or packet size")
    h, leap, period, ri, base, origin, trained, _, clock_flags, *rates = slp.GROUP.unpack_from(data, CLOCK_OFFSET)
    if trained > slp.MARKERS:
        raise ValueError("Incorrect SLT1 training count")

    rows = []
    for index in range(complete):
        offset = ROWS_OFFSET + index * stride
        row = slp.decode_visit(data, offset, index, include_markers)
        arm, pair, slot, shape, started, checksum, quiet = EXTRA.unpack_from(
            data, offset + slp.ROW_SIZE + slp.EXTRA.size)
        row.update(arm=arm, pair=pair, cut_slot=slot, shape=shape, started=started,
                   checksum=checksum, quiet=quiet, excess=row["clocks"] - quiet)
        if include_markers and stride == PAIRED_STRIDE:
            row["extra_witnesses"] = slp.markers(data, offset + STRIDE, 2)
        rows.append(row)
    packet = dict(box=box, version=version, profile=profile, flags=flags, elapsed=elapsed, restored=restored,
                  horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin,
                  trained=trained, clock_flags=clock_flags, rates=rates, complete=complete,
                  expected=expected, restored_bytes=restored_bytes, saved=saved, rows=rows)
    if include_markers:
        packet["training"] = slp.markers(data, CLOCK_OFFSET + slp.GROUP.size, trained)
    return packet


def edge_intervals(packet, row):
    rates = (4 * packet["period"] + Fraction(packet["rates"][0], packet["rates"][1]),
             4 * packet["period"] + Fraction(packet["rates"][4], packet["rates"][5]))
    first, last = row["guest_edge"], row["last_edge"]
    for n in range(row["edges"]):
        back = row["edges"] - n - 1
        lo = max(first[0] + floor(rates[0] * n), last[0] - ceil(rates[1] * back))
        hi = min(first[1] + ceil(rates[1] * n), last[1] - floor(rates[0] * back))
        if lo > hi:
            raise ValueError(f"Empty edge projection in row {row['index']}")
        yield lo, hi


def fetch_windows(interval, phase):
    """Use SPA1's open-left windows and retain each intersecting outcome."""
    lo, hi = interval
    bias = LAUNCH_BIAS[phase % 3]
    start = (lo - 2 * bias + 3) % 60
    end = start + hi - lo
    stalls = set()
    for period in range(end // 60 + 1):
        first = start - 60 * period
        last = end - 60 * period
        if first <= 6 and last > 0 or first <= 27 and last > 24:
            stalls.add(3)
        if first <= 0 <= last or first <= 24 and last > 6 or first <= 60 and last > 27:
            stalls.add(0)
    return stalls


def predict_train(packet, row, carry, *, skip=0, seeds=(0,)):
    # No measured total enters this recurrence. Marginal edge
    # projections can overcount mutually incompatible trajectories.
    live = set(seeds)
    for index, (lo, hi) in enumerate(edge_intervals(packet, row)):
        if index < skip:
            continue
        next_live = set()
        for accrued in live:
            shift = 2 * accrued if carry else 0
            next_live.update(accrued + s for s in fetch_windows((lo - shift, hi - shift), row["phase"]))
        live = next_live
    return sorted(live)


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def mixed_transfer(packets):
    """Seed the prediction from matched two-edge original-loop rows.

    Continue with the fetch exposure rule only as a transfer hypothesis.
    Keep each seed allowed by the measured brackets and report absent
    controls rather than borrowing a different launch or BANK parity.
    """
    short = defaultdict(list)
    holdouts = []
    for packet in packets:
        for row in packet["rows"]:
            if not row["arm"] or row["shape"] != 1 or row["cut_slot"]:
                continue
            key = (packet["horizontal"], row["arm"], row["phase"], row["age"], row["polarity"])
            if row["edges"] == 2:
                short[key].append(row)
            elif row["edges"] > 2:
                holdouts.append((packet, row, key))
    comparisons = []
    for packet, row, key in holdouts:
        first, second = list(edge_intervals(packet, row))[:2]
        seeds = sorted({r["excess"] for r in short[key]
                        if overlap(r["guest_edge"], first) and overlap(r["last_edge"], second)})
        prediction = predict_train(packet, row, True, skip=2, seeds=seeds)
        comparisons.append(dict(profile=packet["profile"], row=row["index"], arm=row["arm"], edges=row["edges"],
                                polarity=row["polarity"], seeds=seeds, predicted=prediction, observed=row["excess"],
                                overlap=row["excess"] in prediction if seeds else None))
    return comparisons


def expected(packet, row):
    quiet = row["quiet"]
    if row["guest_edge"][0] > 2 * quiet + 8:
        return quiet
    if not row["automatic"] or row["arm"] or not row["edges"]:
        return -1
    if row["cut_slot"] and row["last_edge"][0] > 2 * (quiet + 3) + 8:
        edge = predict_excess(row["guest_edge"], row["phase"])
        return quiet + edge if edge is not None and row["guest_edge"][1] < 2 * (quiet - 240) else -1
    if row["last_edge"][1] < 2 * (quiet - 240):
        live = predict_train(packet, row, True)
        if len(live) == 1:
            return quiet + live[0]
    return -1


def mixed_expected(packet, row):
    quiet = row["quiet"]
    first = row["guest_edge"]
    if first[0] > 2 * quiet + 8:
        return quiet
    if packet["horizontal"] != 3093:
        return -1

    offset = 1800 * row["pair"]
    subject = tuple(edge - offset for edge in row["last_edge"])
    falling = (row["line"] + row["edges"] - 1 - row["rise"]) & 1

    def inside(edge, lo, hi):
        return lo <= edge[0] <= edge[1] <= hi

    arm, slot, shape = row["arm"], row["cut_slot"], row["shape"]
    if row["edges"] == 1:
        if subject[1] < 1000 and inside(first, 3908, 3921):
            return quiet
        if row["automatic"]:
            if slot == 15 and shape == 2 and inside(subject, 1436, 1440) and (arm != 3 or not falling):
                return quiet + (0 if arm == 3 else 3)
            if shape == 0 and subject[1] <= 1433:
                return quiet
        return -1
    if row["edges"] != 2:
        return -1
    if shape == 0 and row["automatic"] and first[1] <= 3916 and subject[1] <= 1430:
        return quiet
    if not inside(first, 3915, 3921):
        return -1
    if slot == 17 and shape == 2 and arm == 2 and row["automatic"] and inside(subject, 1433, 1438):
        return quiet + 3
    if row["automatic"] and slot == 15 and shape == 2 and inside(subject, 1433, 1438):
        return quiet + (0 if arm == 3 else 3)
    if row["automatic"] and slot == 14:
        if shape == 0 and arm != 1 and inside(subject, 1431, 1434):
            return quiet
        if shape == 2 and arm == 3 and inside(subject, 1431, 1438):
            return quiet
    return -1


def paired_coordinates(packet, row):
    single = packet["profile"] >= 0x17C
    edges = row["edges"]
    if edges == 0:
        return "quiet", row["guest_edge"]
    if edges == 1 and not single:
        return "prefix", row["guest_edge"]
    return "subject", tuple(n - 1800 * row["pair"] for n in row["last_edge"])


def paired_expected(packet, row):
    kind, edge = paired_coordinates(packet, row)
    single = packet["profile"] >= 0x17C
    quiet = row["quiet"]

    def inside(interval, lo, hi):
        return lo <= interval[0] <= interval[1] <= hi

    first = row["guest_edge"]
    quiet_first = inside(first, 3908, 3921) or inside(first, 3928, 3944)
    if kind == "quiet":
        return quiet
    if kind == "prefix":
        if quiet_first:
            return quiet
        if inside(first, 3900, 3903) or inside(first, 3924, 3925):
            return quiet + 3
        return -1
    if not single and not quiet_first:
        return -1
    displaced = row["arm"] == 3
    if inside(edge, 1425, 1432) or inside(edge, 1448 if displaced else 1445, 1455):
        return quiet
    if inside(edge, 1434 if single else 1433, 1437 if single and not displaced else 1438):
        return quiet + (0 if displaced else 3)
    return -1


def check_paired_witnesses(packet, row):
    rate = packet["rates"]
    low, high = Fraction(rate[0], rate[1]), Fraction(rate[4], rate[5])
    period = 4 * packet["period"] + (low + high) / 2
    coarse = Fraction(floor(32 * low) - 1, 32), Fraction(ceil(32 * high) + 1, 32)
    marks = row["witnesses"] + row["extra_witnesses"]
    if len(marks) != 6 or any(not mark["stage"] for mark in marks):
        raise ValueError(f"SLT1 visit {row['index']} missing enabled witness")
    limits = []
    for mark in marks:
        before = delta(mark["pre"][-1][2], packet["base"])
        line = floor(4 * before / period + Fraction(1, 2)) + 1
        limits.append(constraint(mark, line, packet["base"], packet["period"]))
    # Solve the affine constraints together in rational arithmetic.
    clock = Clock(limits, coarse)
    first = row["line"]
    last = first + (row["edges"] == 2)
    opening = 4 * delta(row["opening"][2], packet["base"]) + 2 * row["half"]
    for line, guest in ((first, row["guest_edge"]), (last, row["last_edge"])):
        shift = 4 * line * packet["period"] - opening
        lo, hi = (x + shift for x in clock.at(line))
        if not guest[0] <= lo <= hi <= guest[1]:
            raise ValueError(f"SLT1 visit {row['index']} excludes its independent BANK fit")


def check_paired_plan(packet, row):
    profile = packet["profile"]
    cadence = PAIRED_CADENCES[(profile - 0x176) // 2]
    single = profile >= 0x17C
    count = (3 * PAIRED_STEPS + (0 if single else PAIRED_STEPS) + 3) * 2
    if (packet["expected"], packet["horizontal"], packet["leap"]) != (count, cadence, cadence << 16 | cadence):
        raise ValueError("SLT1 paired scope changed row count or horizontal divider")
    cell = count - 1 - row["index"] if profile & 1 else row["index"]
    if cell < 6 * PAIRED_STEPS:
        edges, pair = (1, 2) if single else (2, 8)
        arm, mode = 2 + cell % 3, 1 - cell // 3 % 2
    else:
        index = cell - 6 * PAIRED_STEPS
        arm, mode = (2 if not single and index < 2 * PAIRED_STEPS else 2 + cell % 3), 1 - index % 2
        edges, pair = (1, 2) if not single and index < 2 * PAIRED_STEPS else (0, 0)
    if (row["edges"], row["pair"], row["arm"], row["automatic"], row["phase"], row["cut_slot"],
        row["shape"], row["polarity"]) != (
            edges, pair, arm, mode, 5, 15, 2, "fall" if single and edges else "rise"):
        raise ValueError(f"SLT1 visit {row['index']} changed order, phase, shape or first BANK polarity")
    if mode and edges and bool(row["ri_after"] & RI_BANK) == (single or edges == 2):
        raise ValueError(f"SLT1 visit {row['index']} final BANK read disagrees with the projected edge")


def paired_comparisons(packets):
    """Match only intersecting BANK brackets for the same physical fixture."""
    cells = defaultdict(list)
    prefixes = defaultdict(list)
    for packet in packets:
        if packet["version"] != 3:
            continue
        for row in packet["rows"]:
            if row["flags"] or not row["complete"]:
                continue
            kind, edge = paired_coordinates(packet, row)
            fixture = packet["horizontal"], row["edges"], row["arm"], kind
            visit = dict(profile=packet["profile"], index=row["index"], edge=edge,
                         mode=row["automatic"], first=row["guest_edge"], excess=row["excess"],
                         expected=row["expected"])
            cells[fixture].append(visit)
            if kind == "prefix":
                prefixes[packet["horizontal"], row["automatic"]].append(visit)

    paired = []
    for (horizontal, edges, arm, kind), visits in sorted(cells.items()):
        for a in (visit for visit in visits if visit["mode"]):
            for b in (visit for visit in visits if not visit["mode"]):
                if not overlap(a["edge"], b["edge"]) or (edges == 2 and not overlap(a["first"], b["first"])):
                    continue
                if kind == "quiet":
                    continue
                pair = dict(horizontal=horizontal, kind=kind, edges=edges, arm=arm,
                            enabled=a, paused=b)
                if edges == 2:
                    pair["matched_prefix_excess"] = [
                        sorted({q["excess"] for q in prefixes[horizontal, subject["mode"]]
                                if overlap(q["first"], subject["first"])})
                        for subject in (a, b)
                    ]
                paired.append(pair)
    return paired


def check(packet):
    coverage = slp.check(packet)
    wrong = Counter()
    holdouts = []
    for row in packet["rows"]:
        if packet["version"] == 3:
            decision = paired_expected(packet, row)
            check_paired_plan(packet, row)
            if "extra_witnesses" in row:
                check_paired_witnesses(packet, row)
        elif packet["version"] == 2:
            decision = mixed_expected(packet, row)
        else:
            decision = expected(packet, row)
        if decision != row["expected"]:
            raise ValueError(f"SLT1 visit {row['index']} guest/host grade differs")
        if packet["version"] >= 2 and decision >= 0:
            opening, half = row["opening"][2], row["opening_half"]
            if ((row["terminal"] - opening) & 0xffffffff) != (decision - 93 + half) // 2:
                raise ValueError(f"SLT1 visit {row['index']} terminal grade differs")
            if row["shape"] >= 2 and ((row["interior"][1] - opening) & 0xffffffff) != (decision - 213 + half) // 2:
                raise ValueError(f"SLT1 visit {row['index']} quiet suffix grade differs")
        if decision >= 0 and row["excess"]:
            wrong["lossless_fetch"] += 1
        if decision >= 0 and row["reset_expected"] >= 0 and row["reset_expected"] != decision:
            wrong["forget_displacement"] += 1
        if decision >= 0 and row["arm"] and row["cut_slot"] >= 14:
            after_load = row["cut_slot"] >= (15 if row["arm"] == 3 else 14)
            wrong["zero_cost_load"] += after_load
        if row["cut_slot"] and row["arm"]:
            has_store = row["cut_slot"] >= (17 if row["arm"] == 3 else 16) and row["arm"] != 4
            wrong["drop_subject_store"] += has_store
            wrong["store_in_sham"] += row["arm"] == 4 and row["cut_slot"] >= 16
        if not row["cut_slot"]:
            carried = predict_train(packet, row, True)
            reset = predict_train(packet, row, False)
            holdouts.append(dict(index=row["index"], arm=row["arm"], edges=row["edges"], parity=row["parity"],
                                 excess=row["excess"], carried=carried, reset=reset,
                                 overlap=row["excess"] in carried))
    coverage["counterexamples"] = wrong
    coverage["train_predictions"] = holdouts
    return coverage


def compare_sweeps(packets):
    """Report observed durations for every overlapping pair of edge brackets.

    A bracket overlap permits a match. It cannot prove equal physical phase.
    Keep every duration on either side when the reciprocal orders disagree.
    """
    cells = defaultdict(list)
    for packet in packets:
        for row in packet["rows"]:
            if row["cut_slot"] and row["edges"] == 2 and row["automatic"] and row["arm"]:
                key = (packet["horizontal"], row["phase"], row["parity"], row["age"], row["cut_slot"],
                       row["shape"], row["pair"])
                cells[key].append(row)

    report = []
    for (cadence, phase, parity, age, cut, shape, pair), rows in sorted(cells.items()):
        times = defaultdict(lambda: defaultdict(set))
        for row in rows:
            if any(other["arm"] == 2 and row["polarity"] == other["polarity"] and
                   overlap(row["guest_edge"], other["guest_edge"]) and
                   overlap(row["last_edge"], other["last_edge"]) for other in rows):
                times[row["polarity"]][row["arm"]].add(row["excess"])
        for polarity, matched in sorted(times.items()):
            report.append(dict(cadence=cadence, phase=phase, parity=parity, polarity=polarity, age=age, cut=cut, shape=shape, pair=pair,
                               excess={arm: sorted(outcomes) for arm, outcomes in sorted(matched.items())}))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--markers", action="store_true")
    args = parser.parse_args()
    try:
        packets = {str(path): decode(path.read_bytes(), args.markers or args.check) for path in args.packets}
        sweeps = compare_sweeps(packets.values())
        mixed = mixed_transfer(packets.values())
        paired = paired_comparisons(packets.values())
        for packet in packets.values():
            if args.check:
                packet["coverage"] = check(packet)
            if not args.markers:
                packet.pop("training", None)
                for row in packet["rows"]:
                    row.pop("witnesses", None)
                    row.pop("extra_witnesses", None)
            if not args.rows:
                del packet["rows"]
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(dict(packets=packets, sweeps=sweeps, mixed_transfer=mixed, paired=paired), indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
