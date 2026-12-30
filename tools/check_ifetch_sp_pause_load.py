#!/usr/bin/env python3
"""Check #1457 SPL1 and compare edge excess above each body's quiet cost."""

import argparse
from fractions import Fraction
import json
from math import ceil
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    BAD_APERTURE, GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT,
    decode_row, delta, markers, predict_excess, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, compare_rows, locate, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, matched_edge, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xB2, 0xB7
HOLD_FIRST, HOLD_LAST, HOLD_AGE = 0x11A, 0x11B, 416
AGES, FIRST_AGE, AGE_STEP = 52, 392, 48
ARMS = ("alu", "imem-first", "imem-second", "imem-both", "dmem-first")
QUIET_COST = (0, 27, 27, 54, 27)
ROWS = (AGES + PHASES) * len(ARMS) * 2


def decode(data):
    mailbox = None
    if data[:4] != b"SPL1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    holdout = HOLD_FIRST <= profile <= HOLD_LAST and version == 2
    if (magic != 0x53504C31 or version not in (1, 2) or groups != 1
            or not (FIRST <= profile <= LAST or holdout)):
        raise ValueError("Invalid SPL1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SPL1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SPL1 packet dimensions")
    panel, reverse = divmod(profile - FIRST, 2)
    first_age = HOLD_AGE if holdout else FIRST_AGE + AGE_STEP * panel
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
    return dict(profile=profile, version=version, flags=flags, elapsed=elapsed, saved=saved,
                group=group, mailbox=mailbox, holdout=holdout, panel=panel if not holdout else None,
                reverse=bool(reverse), first_pc=0xA400182C, second_pc=0xA4001830,
                imem_addresses=(0xA4001400, 0xA4001404), dmem_address=0xA4000400)


def verify_row(row, group, holdout=False, allowed_flags=0):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = (slot + holdout) % PHASES if slot < AGES else slot - AGES
    realized_phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < AGES else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], phase, half, clocks, classification)
            or not row["complete"] or row["flags"] & ~allowed_flags
            or phase != realized_phase or row["opening"][2] != row["target"]):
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


def reply_excess(arm, phase, edge, data_offset=2):
    """Enumerate the cost set over the closed, independent BANK enclosure."""
    active = 1 if arm == 4 else arm
    turns = [-40]
    fetch = turns[0]
    for mask in (1, 2):
        if active & mask:
            fetch += 18
            turns.append(fetch + data_offset)
        fetch += 20
        turns.append(fetch + int(bool(active & mask)))
    bias = 2 * LAUNCH_BIAS[phase % 3]
    first, last = (ceil((Fraction(bound) - bias) / 3) - 260 for bound in edge)
    turns.extend(range(fetch + 20, last + 1, 20))
    occupied = {turn + offset for turn in turns for offset in (0, 1, 8)}
    return sorted({3 if slot in occupied else 0 for slot in range(first, last + 1)})


def analyze(packet, allow_model_mismatch=False):
    group = packet["group"]
    scored = packet["version"] == 2
    allowed_flags = BAD_APERTURE if scored and allow_model_mismatch else 0
    if (packet["flags"] != group["flags"] or packet["flags"] & ~allowed_flags
            or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and passing_result(packet["mailbox"]) != (packet["flags"] == 0)):
        raise ValueError(f"SPL1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group, packet["holdout"], allowed_flags)
        locate(row, group, training, False)
        row["edge_cpu_clocks"] = [str(Fraction(x) / 2) for x in row["edge_half_cpu_clocks"]]
        cells[row["slot"], row["automatic"], row["arm"]] = row
    for row in group["rows"]:
        quiet = cells[AGES + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]
        if row["slot"] < AGES:
            row["reply_guest_costs"] = reply_excess(row["arm"], row["phase"], row["guest_edge"])
            row["reply_fit_costs"] = reply_excess(row["arm"], row["phase"], row["edge_half_cpu_clocks"])
            row["local_sample_fit_costs"] = reply_excess(row["arm"], row["phase"], row["edge_half_cpu_clocks"], -4)
            rejected = row["excess_clocks"] not in row["reply_guest_costs"]
            if scored and rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent guest aperture verdict")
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
    if scored and bool(group["flags"] & BAD_APERTURE) != any(
            row["flags"] & BAD_APERTURE for row in group["rows"]):
        raise ValueError("SPL1 waveform flags disagree with its visits")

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
    parser.add_argument("--allow-model-mismatch", action="store_true",
                        help="verify a packet that records a reply-timing mismatch")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                analyze(packet, args.allow_model_mismatch)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
