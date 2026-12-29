#!/usr/bin/env python3
"""Decode SPP1 and compare paired stores on independently enclosed RCP slots."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, SLOTS, VISIT,
    decode_row, delta, markers, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, compare_rows, locate, verify_pause
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xA6, 0xB1
WORDS, WITNESS = Struct(">4I"), Struct(">12I")
STRIDE = VISIT.size + WORDS.size + 4 * WITNESS.size
PER_PLACEMENT = (SLOTS + PHASES) * 8
ROWS = 2 * PER_PLACEMENT
ARMS = ("neither", "first", "second", "both")


def case(profile):
    variant, reverse = divmod(profile - FIRST, 2)
    if variant < 4:
        return "imem", 1 + variant // 2, 10 + 2 * (variant % 2), bool(reverse)
    return "dmem", variant - 3, 11, bool(reverse)


def witness(data, offset, index):
    first, pre_hi, pre_ri, last, *rest = WITNESS.unpack_from(data, offset)
    return dict(pre=[(first, None, None), (None, pre_ri, pre_hi)], post=[(None, None, last)],
                stamps=rest[:6], value=rest[6], confirm=[(None, rest[7], None)], phase=index % PHASES,
                stage=bool(first or pre_hi))


def decode(data):
    mailbox = None
    if data[:4] != b"SPP1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x53505031, 1, 1) or not FIRST <= profile <= LAST:
        raise ValueError("Invalid SPP1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SPP1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SPP1 packet dimensions")
    bank, gap, base_slot, reverse = case(profile)
    rows = []
    for i in range(count):
        offset = end + i * STRIDE
        words = WORDS.unpack_from(data, offset + VISIT.size)
        walk = ROWS - i - 1 if reverse else i
        placement, within = divmod(walk, PER_PLACEMENT)
        slot, arm = divmod(within // 2, len(ARMS))
        start_witness = offset + VISIT.size + WORDS.size
        witnesses = [witness(data, start_witness + j * WITNESS.size, i * 4 + j) for j in range(4)]
        row = decode_row(data, offset, i, witnesses)
        rows.append(dict(row, words=words, arm=arm, treatment=ARMS[arm],
                         first_slot=base_slot + placement, second_slot=base_slot + placement + gap,
                         planned_slot=slot, planned_automatic=1 - walk % 2))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    return dict(profile=profile, flags=flags, elapsed=elapsed, saved=saved, group=group, mailbox=mailbox,
                bank=bank, gap=gap, reverse=reverse, fetch_pc=0xA4001830,
                destinations=(0xA4001400, 0xA4001404) if bank == "imem" else (0xA4000400, 0xA4000404))


def verify_row(row, group):
    index = row["index"]
    slot, arm = row["planned_slot"], row["arm"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < SLOTS else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], slot % PHASES, half, clocks, classification)
            or not row["complete"] or row["flags"] or phase != row["phase"] or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} did not qualify its requested opening")
    verify_pause(row, group)
    expected = [0x5F217F64 ^ (k * 0x183D) for k in range(4)]
    for i in (0, 1):
        if arm & (1 << i):
            expected[i + 1] = STORE_VALUE
    if (row["words"] != tuple(expected) or row["vi"] or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed its code or destination guards")
    row["closing_half"] = close_half


def matched_edge(rows):
    bounds = [tuple(map(Fraction, r["edge_half_cpu_clocks"])) for r in rows]
    lo, hi = max(a for a, _ in bounds), min(b for _, b in bounds)
    slots = {r["closed_slot"] for r in rows}
    references = {r["ordinary_reference"] for r in rows}
    if lo > hi:
        return None, None, None
    return ([str(lo), str(hi)], next(iter(slots)) if len(slots) == 1 else None,
            next(iter(references)) if len(references) == 1 else None)


def quartet(rows):
    common, closed, ordinary = matched_edge(rows)
    store_edge, store_slot, store_ordinary = matched_edge(rows[1:])
    values = [r["excess_clocks"] for r in rows]
    return dict(
        first_slot=rows[0]["first_slot"], second_slot=rows[0]["second_slot"],
        slot=rows[0]["slot"], phase=rows[0]["phase"], automatic=rows[0]["automatic"],
        visits=[r["index"] for r in rows], excess=values,
        common_edge=common, closed_slot=closed, ordinary_reference=ordinary,
        interaction=values[3] - values[2] - values[1] + values[0] if closed is not None else None,
        store_edge=store_edge, store_slot=store_slot, store_ordinary_reference=store_ordinary,
        both_minus_singles=[values[3] - values[1], values[3] - values[2]] if store_slot is not None else None,
    )


def analyze(packet):
    group = packet["group"]
    if (packet["flags"] or group["flags"] or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != ROWS or len(group["training"]) != MARKERS
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SPP1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group)
        locate(row, group, training, False)
        cells[row["first_slot"], row["slot"], row["automatic"], row["arm"]] = row
        if row["slot"] >= SLOTS:
            count = row["arm"].bit_count()
            baseline = 1232 + LAUNCH_BIAS[row["phase"] % 3] + count * (9 if packet["bank"] == "imem" else 3)
            if row["clocks"] != baseline:
                raise ValueError(f"Visit {row['index']} failed its quiet schedule")
    for row in group["rows"]:
        quiet = cells[row["first_slot"], SLOTS + row["phase"], row["automatic"], row["arm"]]
        row["quiet_index"] = quiet["index"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]
    packet["quartets"], packet["pairs"] = [], []
    for first, slot, automatic, arm in cells:
        if slot >= SLOTS or arm:
            continue
        rows = [cells[first, slot, automatic, arm] for arm in range(4)]
        packet["quartets"].append(quartet(rows))
        for left, right in ((1, 0), (2, 0), (3, 1), (3, 2), (3, 0)):
            packet["pairs"].append(compare_rows(rows[left], rows[right], f"{ARMS[left]}-minus-{ARMS[right]}"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packets = []
    for path in args.paths:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                analyze(packet)
        except (ValueError, OSError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
