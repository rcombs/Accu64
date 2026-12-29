#!/usr/bin/env python3
"""Check #1457 SPL1 and compare edge excess above each body's quiet cost."""

import argparse
from fractions import Fraction
import json
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT,
    decode_row, delta, markers, predict_excess, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, compare_rows, locate, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, matched_edge, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xB2, 0xB7
AGES, FIRST_AGE, AGE_STEP = 52, 392, 48
ARMS = ("alu", "imem-first", "imem-second", "imem-both", "dmem-first")
QUIET_COST = (0, 27, 27, 54, 27)
ROWS = (AGES + PHASES) * len(ARMS) * 2


def decode(data):
    mailbox = None
    if data[:4] != b"SPL1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x53504C31, 1, 1) or not FIRST <= profile <= LAST:
        raise ValueError("Invalid SPL1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SPL1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SPL1 packet dimensions")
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
            requested_edge_age=FIRST_AGE + AGE_STEP * panel + slot if slot < AGES else 1900,
        ))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    return dict(profile=profile, flags=flags, elapsed=elapsed, saved=saved, group=group, mailbox=mailbox,
                panel=panel, reverse=bool(reverse), first_pc=0xA400182C, second_pc=0xA4001830,
                imem_addresses=(0xA4001400, 0xA4001404), dmem_address=0xA4000400)


def verify_row(row, group):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = slot % PHASES if slot < AGES else slot - AGES
    realized_phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < AGES else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], phase, half, clocks, classification)
            or not row["complete"] or row["flags"] or phase != realized_phase or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed its guest checks or did not qualify the requested opening")
    verify_pause(row, group)
    bank = int(arm != 4)
    expected = tuple(0x5F217F64 ^ (k * 0x183D) for k in range(4 * bank, 4 * (bank + 1)))
    loads = expected[1] if arm & 1 or arm == 4 else 0x6211, expected[2] if arm & 2 else 0x6212
    if (row["words"] != expected or row["load_results"] != loads or row["vi"]
            or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed its load or code guards")
    row["closing_half"] = close_half
    row["cost_over_alu_quiet"] = clocks - (1232 + LAUNCH_BIAS[phase % 3])
    if slot >= AGES and row["cost_over_alu_quiet"] != QUIET_COST[arm]:
        raise ValueError(f"Visit {index} disagrees with the exact quiet schedule")


def analyze(packet):
    group = packet["group"]
    if (packet["flags"] or group["flags"] or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SPL1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group)
        locate(row, group, training, False)
        row["edge_cpu_clocks"] = [str(Fraction(x) / 2) for x in row["edge_half_cpu_clocks"]]
        cells[row["slot"], row["automatic"], row["arm"]] = row
    for row in group["rows"]:
        quiet = cells[AGES + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]
        if row["slot"] < AGES:
            # A fetch-only counterfactual may place the edge after any
            # whole number of completed quiet reads. It does not model
            # how the edge lands inside a read or changes the pipeline.
            edge = tuple(map(Fraction, row["edge_half_cpu_clocks"]))
            references = [
                predict_excess(tuple(t - 2 * cost for t in edge), row["phase"])
                for cost in range(0, QUIET_COST[row["arm"]] + 1, 27)
            ]
            row["fetch_only_references"] = references
            row["whole_read_fetch_model_excluded"] = (
                all(x is not None for x in references) and row["excess_clocks"] not in references)

    packet["pairs"], packet["quartets"] = [], []
    for slot in range(AGES):
        for automatic in (0, 1):
            rows = [cells[slot, automatic, arm] for arm in range(len(ARMS))]
            for left, right in ((1, 0), (2, 0), (3, 1), (3, 2), (4, 0), (1, 4)):
                comparison = compare_rows(rows[left], rows[right], f"{ARMS[left]}-minus-{ARMS[right]}")
                packet["pairs"].append(dict(comparison, requested_edge_age=rows[0]["requested_edge_age"],
                                            phase=rows[0]["phase"], automatic=automatic))
            common, closed, ordinary = matched_edge(rows[:4])
            excess = [row["excess_clocks"] for row in rows[:4]]
            packet["quartets"].append(dict(
                requested_edge_age=rows[0]["requested_edge_age"], phase=rows[0]["phase"],
                automatic=automatic, excess=excess, common_edge=common, closed_slot=closed,
                ordinary_reference=ordinary,
                interaction=excess[3] - excess[2] - excess[1] + excess[0] if closed is not None else None,
            ))
        for arm, treatment in enumerate(ARMS):
            enabled, paused = cells[slot, 1, arm], cells[slot, 0, arm]
            comparison = compare_rows(paused, enabled, "paused-minus-enabled")
            packet["pairs"].append(dict(comparison, treatment=treatment,
                                        requested_edge_age=enabled["requested_edge_age"], phase=enabled["phase"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guards and refit the independent edge")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                analyze(packet)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
