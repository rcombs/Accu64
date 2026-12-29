#!/usr/bin/env python3
"""Check SMT1 and align the four read/write arms on the fitted edge."""

import argparse
from collections import defaultdict
from fractions import Fraction
from itertools import product
import json
from math import ceil
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    BAD_APERTURE, GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT,
    decode_row, delta, markers, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, locate, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xBC, 0xC5
LATE_FIRST, LATE_LAST, LATE_FIRST_AGE = 0xCC, 0xD1, 492
TIGHT_FIRST, TIGHT_LAST, TIGHT_FIRST_AGE = 0xEE, 0xF9, 392
FIRST_AGE, AGE_STEP, AGES, POST_TAP = 416, 60, 66, 24
ARMS = ("alu", "stores", "reads", "stores-reads")
COSTS = (0, 18, 54, 72)
TIGHT_COSTS = (0, 9, 27, 36)
ROWS = (AGES + PHASES) * len(ARMS) * 2
PAIRS = ((0xA4001400, 0xA4001404), (0xA4001600, 0xA4001604))
PCS = (0xA4001828, 0xA4001830, 0xA400183C, 0xA4001840)


def decode(data):
    mailbox = None
    if data[:4] != b"SMT1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    original = FIRST <= profile <= LAST
    late_loads = LATE_FIRST <= profile <= LATE_LAST
    tight = TIGHT_FIRST <= profile <= TIGHT_LAST
    if (magic, groups) != (0x534D5431, 1) or not (
            original and version in (1, 2) or late_loads and version == 2 or tight and version == 3):
        raise ValueError("Invalid SMT1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SMT1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SMT1 packet dimensions")
    variant, reverse = divmod(profile - (TIGHT_FIRST if tight else LATE_FIRST if late_loads else FIRST), 2)
    panel, gap = divmod(variant, 3) if tight else (variant, None)
    base_age = TIGHT_FIRST_AGE if tight else LATE_FIRST_AGE if late_loads else FIRST_AGE
    first_age = base_age + panel * AGE_STEP
    rows = []
    for i in range(count):
        offset = end + i * STRIDE
        walk = ROWS - 1 - i if reverse else i
        slot, arm = divmod(walk // 2, len(ARMS))
        start_witness = offset + VISIT.size + WORDS.size
        witnesses = [witness(data, start_witness + j * WITNESS.size, i * 4 + j) for j in range(4)]
        row = decode_row(data, offset, i, witnesses)
        row["load_results"] = row.pop("warm"), row.pop("requested_count")
        rows.append(dict(
            row, words=WORDS.unpack_from(data, offset + VISIT.size), arm=arm, treatment=ARMS[arm],
            planned_slot=slot, planned_automatic=1 - walk % 2,
            requested_edge_age=first_age + slot if slot < AGES else 1900,
        ))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    pcs = PCS[:2] + tuple(pc + 4 for pc in PCS[2:]) if late_loads else PCS
    packet = dict(profile=profile, version=version, flags=flags, elapsed=elapsed, saved=saved,
                  group=group, mailbox=mailbox, panel=panel, late_loads=late_loads,
                  reverse=bool(reverse), data_pairs=PAIRS, pcs=pcs)
    if tight:
        load_pc = 0xA4001830
        packet.update(intervening_alus=gap, pcs=(load_pc - 4 * (1 + gap), load_pc),
                      data_addresses=(PAIRS[0][0], PAIRS[1][0]))
    return packet


def verify_row(row, group, allowed_flags=0, tight=False):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < AGES else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], slot % PHASES, half, clocks, classification)
            or not row["complete"] or row["flags"] & ~allowed_flags
            or phase != row["phase"] or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed the qualified opening")
    verify_pause(row, group)
    seed = tuple(0x5F217F64 ^ (k * 0x183D) for k in (1, 2, 5, 6))
    expected = ((STORE_VALUE, seed[1] if tight else 0x6A71) if arm & 1 else seed[:2]) + seed[2:]
    loaded = (seed[2], 0x6212 if tight else seed[3]) if arm & 2 else (0x6211, 0x6212)
    if (row["words"] != expected or row["load_results"] != loaded or row["vi"]
            or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed its load or data guards")
    cost = clocks - 1232 - LAUNCH_BIAS[phase % 3]
    if slot >= AGES and cost != (TIGHT_COSTS if tight else COSTS)[arm]:
        raise ValueError(f"Visit {index} disagrees with the quiet schedule")
    if tight:
        # Reconstruct the independent Count tap check on the retained half.
        tap = (89 + LAUNCH_BIAS[phase % 3] + half + 30 * POST_TAP + cost) // 2
        if delta(row["interior"][1], row["opening"][2]) != tap:
            raise ValueError(f"Visit {index} disagrees with the post-operation Count tap")
    row["closing_half"] = close_half
    row["cost_over_alu_quiet"] = cost


def predicted_costs(row, edge, late_loads):
    """Project both endpoints of the independent closed BANK bracket."""
    bias = LAUNCH_BIAS[row["phase"] % 3]
    lo, hi = (ceil((Fraction(e) - 2 * bias) / 3) - 260 for e in edge)
    arm = row["arm"]
    exposed = {26, 27, 34, 45, 46, 60} if arm & 1 else {20, 21, 28, 40, 41, 48}
    offset = 12 if arm & 1 else 0
    first = 80 if late_loads else 60
    turns = [60] if first != 60 and arm & 2 else []
    if arm & 2:
        turns.extend(range(first, first + 4 * 19, 19))
        regular = first + 4 * 19
    else:
        regular = 60
    turns.extend(range(regular, hi - offset + 1, 20))
    exposed.update(origin + offset + turn for origin in turns for turn in (0, 1, 8))
    costs = sorted({3 if slot in exposed else 0 for slot in range(lo, hi + 1)})
    return (lo, hi), costs


def score_matches(row, costs):
    bias = LAUNCH_BIAS[row["phase"] % 3]
    tap = 89 + bias + row["half"] + 30 * POST_TAP + COSTS[row["arm"]]
    return any(row["excess_clocks"] == extra and
               delta(row["interior"][1], row["opening"][2]) == (tap + extra) // 2
               for extra in costs)


def analyze(packet, allow_model_mismatch=False):
    group = packet["group"]
    tight = packet["version"] == 3
    allowed_flags = BAD_APERTURE if packet["version"] == 2 and allow_model_mismatch else 0
    if (packet["flags"] != group["flags"] or packet["flags"] & ~allowed_flags
            or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and passing_result(packet["mailbox"]) != (packet["flags"] == 0)):
        raise ValueError(f"SMT1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group, allowed_flags, tight)
        locate(row, group, training, False, POST_TAP)
        row["edge_cpu_clocks"] = [str(Fraction(x) / 2) for x in row["edge_half_cpu_clocks"]]
        row["profile"] = packet["profile"]
        cells[row["slot"], row["automatic"], row["arm"]] = row
    for row in group["rows"]:
        quiet = cells[AGES + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["quiet_cost"] = quiet["cost_over_alu_quiet"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]
        if row["classification"] == 2 and not tight:
            row["guest_slots"], row["guest_costs"] = predicted_costs(
                row, row["guest_edge"], packet["late_loads"])
            row["fitted_slots"], row["fitted_costs"] = predicted_costs(
                row, row["edge_half_cpu_clocks"], packet["late_loads"])
            row["model_excludes"] = not score_matches(row, row["fitted_costs"])
            rejected = not score_matches(row, row["guest_costs"])
            if packet["version"] == 2 and rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent guest aperture verdict")
    if bool(group["flags"] & BAD_APERTURE) != any(row["flags"] & BAD_APERTURE for row in group["rows"]):
        raise ValueError("SMT1 waveform flags disagree with its visits")


def common_edge(rows, shifts):
    """Match after translating each whole edge interval, in half CPU clocks."""
    edges = [tuple(Fraction(t) - 2 * shift for t in row["edge_half_cpu_clocks"])
             for row, shift in zip(rows, shifts, strict=True)]
    lo, hi = max(lo for lo, _ in edges), min(hi for _, hi in edges)
    slots = {t // 3 for edge in edges for t in edge}
    if lo > hi:
        return None, None
    return [str(lo / 2), str(hi / 2)], next(iter(slots)) if len(slots) == 1 else None


def comparisons(packets):
    """Compare each reciprocal order on a common pre- or post-operation axis."""
    # These translations use the measured quiet cost of each pair, and
    # compare the actual BANK intervals independently of requested age.
    # The shift is a control hypothesis for the named turnaround, not
    # a timestamp of any individual fetch, data request or return.
    views = (
        ("equal-opening", (0, 1, 2, 3), (0, 0, 0, 0)),
        ("mixed-minus-stores-at-equal-opening", (1, 3), (0, 0)),
        ("after-first-store", (0, 1, 2, 3), (0, 9, 0, 9)),
        ("read-turn-after-stores", (2, 3), (0, COSTS[1])),
        ("after-store-pair", (0, 1, 2, 3), (0, COSTS[1], 0, COSTS[1])),
        ("after-first-read", (0, 1, 2, 3), (0, COSTS[1], 27, COSTS[1] + 27)),
        ("after-reads-relative-to-store-only", (1, 3), (0, COSTS[2])),
        ("after-both-pairs", (0, 1, 2, 3), COSTS),
    )
    result = {}
    for name, arms, shifts in views:
        # The partial pair shifts are the isolated SPP1/SPL1 costs.
        # An odd three-clock translation rotates the Count half but
        # preserves the CPU/RCP residue. Keep both measured phases.
        phase_modulus = 3 if any(shift % PHASES for shift in shifts) else PHASES
        by_order = [defaultdict(lambda: defaultdict(list)), defaultdict(lambda: defaultdict(list))]
        for packet in packets:
            for row in packet["group"]["rows"]:
                arm = row["arm"]
                if row["slot"] >= AGES or arm not in arms:
                    continue
                age = row["requested_edge_age"] - shifts[arms.index(arm)]
                key = (packet["late_loads"], age, row["phase"] % phase_modulus, row["automatic"])
                by_order[packet["reverse"]][key][arm].append(row)
        contrast = []
        for reverse, groups in enumerate(by_order):
            for (late_loads, age, phase, automatic), arms_at_edge in sorted(groups.items()):
                if any(arm not in arms_at_edge for arm in arms):
                    continue
                for rows in product(*(arms_at_edge[arm] for arm in arms)):
                    edge, slot = common_edge(rows, shifts)
                    values = [row["excess_clocks"] for row in rows]
                    signed = values[-1] - values[0] if len(rows) == 2 else values[3] - values[2] - values[1] + values[0]
                    contrast.append(dict(
                        reverse=bool(reverse), late_loads=late_loads,
                        requested_aligned_age=age, phase=phase, automatic=automatic,
                        phases=[r["phase"] for r in rows],
                        visits=[[r["profile"], r["index"]] for r in rows], excess=values,
                        common_edge_cpu_clocks=edge, closed_slot=slot,
                        signed_excess=signed if slot is not None else None, shifts=shifts,
                    ))
        result[name] = contrast
    return result


def tight_comparisons(packets):
    """Compare measured singles with the mixed visit on a common BANK axis."""
    at_edge = defaultdict(list)
    for packet in packets:
        if packet["version"] != 3:
            continue
        for row in packet["group"]["rows"]:
            if row["classification"] == 2:
                key = (packet["intervening_alus"], packet["reverse"], row["automatic"],
                       row["requested_edge_age"], row["phase"] % 3, row["arm"])
                at_edge[key].append(row)

    results = {}
    for view, shifts in (("equal-opening", (0, 0, 0, 0)),
                         ("compose-singles-after-store", (9, 0, 9, 0))):
        panel = []
        for (gap, reverse, automatic, age, phase, arm), mixed in sorted(at_edge.items()):
            if arm != 3:
                continue
            groups = [at_edge.get((gap, reverse, automatic, age - shift, phase, a), [])
                      for a, shift in enumerate(shifts[:3])]
            for rows in product(*groups, mixed):
                if any((r["phase"] + shift) % 6 != rows[3]["phase"]
                       for r, shift in zip(rows, shifts, strict=True)):
                    continue
                edge, slot = common_edge(rows, [-shift for shift in shifts])
                alu, store, load, both = (row["excess_clocks"] for row in rows)
                panel.append(dict(
                    intervening_alus=gap, reverse=reverse, automatic=automatic, age=age,
                    phase=rows[3]["phase"], phases=[r["phase"] for r in rows],
                    visits=[[r["profile"], r["index"]] for r in rows],
                    excess=[alu, store, load, both], common_edge_cpu_clocks=edge, closed_slot=slot,
                    composed_excess=store + load - alu if slot is not None else None,
                    signed_residual=both - store - load + alu if slot is not None else None,
                ))
        results[view] = panel
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guest checks and refit BANK edges")
    parser.add_argument("--allow-model-mismatch", action="store_true",
                        help="with --check, decode provisional aperture failures")
    parser.add_argument("--compare", action="store_true", help="show translated comparisons instead of raw visits")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check or args.compare:
                analyze(packet, args.allow_model_mismatch)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    if args.compare:
        original = [p for p in packets if p["version"] < 3]
        results = comparisons(original) if original else {}
        if len(original) != len(packets):
            results["tight"] = tight_comparisons(packets)
    else:
        results = packets
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
