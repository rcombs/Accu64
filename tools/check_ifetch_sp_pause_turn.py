#!/usr/bin/env python3
"""Check SMT1 and align the four read/write arms on the fitted edge."""

import argparse
from collections import defaultdict
from fractions import Fraction
from itertools import product
import json
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT,
    decode_row, delta, markers, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, locate, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xBC, 0xC5
FIRST_AGE, AGE_STEP, AGES, POST_TAP = 416, 60, 66, 24
ARMS = ("alu", "stores", "reads", "stores-reads")
COSTS = (0, 18, 54, 72)
ROWS = (AGES + PHASES) * len(ARMS) * 2
PAIRS = ((0xA4001400, 0xA4001404), (0xA4001600, 0xA4001604))
PCS = (0xA4001828, 0xA4001830, 0xA400183C, 0xA4001840)


def decode(data):
    mailbox = None
    if data[:4] != b"SMT1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x534D5431, 1, 1) or not FIRST <= profile <= LAST:
        raise ValueError("Invalid SMT1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SMT1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SMT1 packet dimensions")
    panel, reverse = divmod(profile - FIRST, 2)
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
            requested_edge_age=FIRST_AGE + panel * AGE_STEP + slot if slot < AGES else 1900,
        ))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    return dict(profile=profile, flags=flags, elapsed=elapsed, saved=saved, group=group, mailbox=mailbox,
                panel=panel, reverse=bool(reverse), data_pairs=PAIRS, pcs=PCS)


def verify_row(row, group):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < AGES else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], slot % PHASES, half, clocks, classification)
            or not row["complete"] or row["flags"] or phase != row["phase"] or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed the qualified opening")
    verify_pause(row, group)
    seed = tuple(0x5F217F64 ^ (k * 0x183D) for k in (1, 2, 5, 6))
    expected = ((STORE_VALUE, 0x6A71) if arm & 1 else seed[:2]) + seed[2:]
    loaded = seed[2:] if arm & 2 else (0x6211, 0x6212)
    if (row["words"] != expected or row["load_results"] != loaded or row["vi"]
            or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed its load or data guards")
    cost = clocks - 1232 - LAUNCH_BIAS[phase % 3]
    if slot >= AGES and cost != COSTS[arm]:
        raise ValueError(f"Visit {index} disagrees with the SRI1 quiet schedule")
    row["closing_half"] = close_half
    row["cost_over_alu_quiet"] = cost


def analyze(packet):
    group = packet["group"]
    if (packet["flags"] or group["flags"] or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SMT1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group)
        locate(row, group, training, False, POST_TAP)
        row["edge_cpu_clocks"] = [str(Fraction(x) / 2) for x in row["edge_half_cpu_clocks"]]
        row["profile"] = packet["profile"]
        cells[row["slot"], row["automatic"], row["arm"]] = row
    for row in group["rows"]:
        quiet = cells[AGES + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["quiet_cost"] = quiet["cost_over_alu_quiet"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]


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
                by_order[packet["reverse"]][age, row["phase"] % phase_modulus, row["automatic"]][arm].append(row)
        contrast = []
        for reverse, groups in enumerate(by_order):
            for (age, phase, automatic), arms_at_edge in sorted(groups.items()):
                if any(arm not in arms_at_edge for arm in arms):
                    continue
                for rows in product(*(arms_at_edge[arm] for arm in arms)):
                    edge, slot = common_edge(rows, shifts)
                    values = [row["excess_clocks"] for row in rows]
                    signed = values[-1] - values[0] if len(rows) == 2 else values[3] - values[2] - values[1] + values[0]
                    contrast.append(dict(
                        reverse=bool(reverse), requested_aligned_age=age, phase=phase, automatic=automatic,
                        phases=[r["phase"] for r in rows],
                        visits=[[r["profile"], r["index"]] for r in rows], excess=values,
                        common_edge_cpu_clocks=edge, closed_slot=slot,
                        signed_excess=signed if slot is not None else None, shifts=shifts,
                    ))
        result[name] = contrast
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guest checks and refit BANK edges")
    parser.add_argument("--compare", action="store_true", help="show translated comparisons instead of raw visits")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check or args.compare:
                analyze(packet)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    print(json.dumps(comparisons(packets) if args.compare else packets, indent=2))


if __name__ == "__main__":
    main()
