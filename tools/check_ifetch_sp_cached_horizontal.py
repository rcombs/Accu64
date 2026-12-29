#!/usr/bin/env python3
"""Check CHR1 and retain independently fitted intervals for every visit."""

import argparse
from fractions import Fraction
import json
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, MARK, MARKERS, PHASES, VISIT, decode_row, delta, markers,
    train, triplets, witness_interval,
)
from check_ifetch_sp_pause_load import AGES, ROWS
from check_ifetch_sp_pause_mixed import STORE_VALUE, compare_rows, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xB8, 0xBB
FIRST_AGE, LOAD_CLOCK, CLOSE_CLOCK = 24, 44, 146
DEMAND_PC = 0x801EA2D0
ARMS = ("alu", "imem", "dmem", "sp-status", "mi-version")
ADDRESSES = (0xA4001400, 0xA4001400, 0xA4000400, 0xA4040010, 0xA4300004)
FIXED_VALUES = (ADDRESSES[0], 0x5F217F64 ^ (4 * 0x183D), 0x5F217F64 ^ 0x183D)
QUIET_COSTS = ((0, 0, 0), (27, 27, 28), (27, 27, 28), (21, 21, 22), (10, 11, 11))


def decode(data):
    mailbox = None
    if data[:4] != b"CHR1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x43485231, 1, 1) or not FIRST <= profile <= LAST:
        raise ValueError("Invalid CHR1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and CHR1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid CHR1 packet dimensions")
    rotation, reverse = divmod(profile - FIRST, 2)
    rows = []
    for i in range(count):
        offset = end + i * STRIDE
        walk = ROWS - 1 - i if reverse else i
        slot, arm = divmod(walk // 2, len(ARMS))
        start_witness = offset + VISIT.size + WORDS.size
        witnesses = [witness(data, start_witness + j * WITNESS.size, i * 4 + j) for j in range(4)]
        row = decode_row(data, offset, i, witnesses)
        tags = row.pop("warm"), row.pop("requested_count")
        address, value, expected, pc = WORDS.unpack_from(data, offset + VISIT.size)
        rows.append(dict(
            row, arm=arm, treatment=ARMS[arm], planned_slot=slot, planned_automatic=1 - walk % 2,
            requested_edge_age=FIRST_AGE + slot if slot < AGES else 1900,
            address=address, read_value=value, expected_value=expected, demand_pc=pc,
            tag_differences=tags, raw_result=VISIT.unpack_from(data, offset)[8],
        ))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    return dict(profile=profile, flags=flags, elapsed=elapsed, saved=saved, group=group, mailbox=mailbox,
                rotation=3 * rotation, reverse=bool(reverse))


def verify_row(row, group, rotation):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = (slot + rotation) % PHASES if slot < AGES else slot - AGES
    realized_phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < AGES else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], phase, half, clocks, classification)
            or not row["complete"] or row["flags"] or phase != realized_phase or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed the qualified opening")
    verify_pause(row, group)
    value = FIXED_VALUES[arm] if arm < len(FIXED_VALUES) else row["expected_value"]
    if (row["tag_differences"] != (0, 0) or row["address"] != ADDRESSES[arm]
            or row["demand_pc"] != DEMAND_PC or row["expected_value"] != value
            or row["read_value"] != value or row["raw_result"] != value
            or row["vi"] or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed the cached image or data witness")
    row["closing_half"] = close_half
    row["body_cost"] = clocks - CLOSE_CLOCK
    if (slot >= AGES or arm == 0) and row["body_cost"] != QUIET_COSTS[arm][phase % 3]:
        raise ValueError(f"Visit {index} has the wrong quiet or ALU-only cost")


def locate(row, group, training):
    period_half = 4 * group["period"] + sum(training.rates) / 2
    projected, residuals = witness_interval(group, row, period_half, training.rates)
    origin = 4 * (delta(row["opening"][2], group["base"]) - row["line"] * group["period"]) + 2 * row["half"]
    lo, hi = (op(g, p - origin) for op, g, p in zip((max, min), row["guest_edge"], projected, strict=True))
    if lo > hi:
        raise ValueError(f"Visit {row['index']} disagrees with the independent edge fit")
    row["edge_half_cpu_clocks"] = [str(lo), str(hi)]
    row["edge_cpu_clocks_from_lw_slot"] = [str(Fraction(x) / 2 - LOAD_CLOCK) for x in (lo, hi)]
    row["witness_residual_bounds"] = residuals
    row["closed_slot"] = lo // 3 if hi // 3 == lo // 3 and row["classification"] == 2 else None
    row["ordinary_reference"] = None
    opening = row["opening"][2]
    taps = (row["entry"], *row["interior"], row["terminal"], row["drain"])
    starts = [2 * delta(stamp, opening) - row["half"] for stamp in taps]
    row["tap_brackets_cpu_clocks"] = [[shift, shift + 1] for shift in starts]


def analyze(packet):
    group = packet["group"]
    if (packet["flags"] or group["flags"] or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"CHR1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group, packet["rotation"])
        locate(row, group, training)
        cells[row["slot"], row["automatic"], row["arm"]] = row
    for row in group["rows"]:
        quiet = cells[AGES + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]

    packet["pairs"] = []
    for slot in range(AGES):
        for automatic in (0, 1):
            for left, right in ((1, 0), (2, 0), (3, 0), (4, 0), (1, 2), (3, 4)):
                a, b = cells[slot, automatic, left], cells[slot, automatic, right]
                pair = compare_rows(a, b, f"{ARMS[left]}-minus-{ARMS[right]}")
                packet["pairs"].append(dict(pair, requested_edge_age=a["requested_edge_age"],
                                            phase=a["phase"], automatic=automatic))
        for arm, treatment in enumerate(ARMS):
            enabled, paused = cells[slot, 1, arm], cells[slot, 0, arm]
            pair = compare_rows(paused, enabled, "paused-minus-enabled")
            packet["pairs"].append(dict(pair, treatment=treatment, phase=enabled["phase"],
                                        requested_edge_age=enabled["requested_edge_age"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guest checks and refit BANK edges")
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
