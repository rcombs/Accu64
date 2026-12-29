#!/usr/bin/env python3
"""Decode the #1457 short mixed-store horizontal aperture."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, MARK, MARKERS, RI_BANK, RI_ENABLE, ROW_SIZE, SLOTS,
    decode_row, delta, markers, predict_excess, timing_matches, train, triplets, witness_interval,
)
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST_PROFILE, REVERSE, DOUBLE, LAST_PROFILE = 0x9C, 0xA0, 0xA4, 0xA5
PHASE = 1
ARMS = ("quiet", "dmem", "imem")
CAPACITY = 2 * len(ARMS) * (SLOTS + 1)
DOUBLE_CAPACITY = 2 * len(ARMS) * SLOTS
MEMORY = Struct(">7I")
BASELINE = (1234, 1237, 1243)
STORE_VALUE = 0x9B6239D5


def decode(data):
    mailbox = None
    if data[:4] != b"SPM1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic != int.from_bytes(b"SPM1", "big") or version != 1 or groups != 1
            or not FIRST_PROFILE <= profile <= LAST_PROFILE):
        raise ValueError("Invalid SPM1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("SPM1 selector disagrees with the mailbox")
    h, leap, period, ri, base, origin, trained, count, guard_flags, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    stride = ROW_SIZE + MEMORY.size
    double_edge = profile >= DOUBLE
    capacity = DOUBLE_CAPACITY if double_edge else CAPACITY
    if trained > MARKERS or count > capacity or len(data) != end + count * stride:
        raise ValueError("Invalid SPM1 packet dimensions")
    rows = []
    for index in range(count):
        offset = end + index * stride
        arm, *words = MEMORY.unpack_from(data, offset + ROW_SIZE)
        if not 0 <= arm < len(ARMS):
            raise ValueError("Invalid SPM1 store arm")
        rows.append(dict(decode_row(data, offset, index), arm=arm, words=words))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard_flags,
                 rows=rows, training=markers(data, start, trained), rates=rates)
    store = 12 if double_edge else 10 + (profile & 3)
    return dict(profile=profile, flags=flags, groups=[group], saved=saved, elapsed=elapsed, mailbox=mailbox,
                opportunities=2 if double_edge else 1, store_slot=store, fetch_slot=12,
                store_pc=0xA4001800 + 4 * store, fetch_pc=0xA4001830)


def verify_row(row, group, profile, capacity):
    index = row["index"]
    reverse = profile >= REVERSE and profile != DOUBLE
    order = capacity - 1 - index if reverse else index
    offer, arm = divmod(order // 2, len(ARMS))
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 1 if offer == SLOTS else 2
    if ((row["slot"], row["arm"], row["automatic"], row["clocks"], row["half"], row["phase"], row["classification"])
            != (offer, arm, 1 - order % 2, clocks, half, PHASE, classification)
            or not row["complete"] or row["flags"] or phase != PHASE or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} did not qualify its requested opening")
    verify_pause(row, group)
    expected = [0x5F217F64 ^ (k * 0x183D) for k in range(6)]
    if arm:
        expected[3 * (arm - 1) + 1] = STORE_VALUE
    if row["words"] != expected or row["vi"] or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC:
        raise ValueError(f"Visit {index} failed its code or store guard")
    row["closing_half"] = close_half


def verify_pause(row, group):
    index = row["index"]
    ri = group["ri"] & ~(RI_BANK | (0 if row["automatic"] else RI_ENABLE))
    if (row["ri_before"] != (ri | RI_BANK) or row["ri_after"] & ~RI_BANK != ri
            or (row["ri_restored"] ^ group["ri"]) & ~RI_BANK):
        raise ValueError(f"Visit {index} has incompatible RI witnesses")
    lower, upper, opened, written = row["guard"]
    resume_lo, resume_hi = row["restore_count"]
    if not (0 < delta(upper, lower) <= 160 and delta(upper, lower) <= delta(opened, lower) < 512
            and delta(opened, lower) <= delta(written, lower) <= 600
            and delta(row["closing"][2], written) < delta(resume_lo, written) <= delta(resume_hi, written)
            and row["guard_line"] < row["line"]):
        raise ValueError(f"Visit {index} has an invalid pause guard")
    if not row["automatic"] and delta(resume_hi, opened) > 140625:
        raise ValueError(f"Visit {index} exceeded its pause budget")
    if (any(delta(lower, m["post"][-1][2]) >= 1 << 31 for m in row["witnesses"][:2])
            or any(delta(m["pre"][0][0], resume_hi) >= 1 << 31 for m in row["witnesses"][2:])):
        raise ValueError(f"Visit {index} has a witness inside the observation aperture")


def locate(row, group, training, double_edge, second_tap=16, verify_ordinary=True):
    period_half = 4 * group["period"] + sum(training.rates) / 2
    projected, residuals = witness_interval(group, row, period_half, training.rates)
    origin = 4 * (delta(row["opening"][2], group["base"]) - row["line"] * group["period"]) + 2 * row["half"]
    lo, hi = (op(g, p - origin) for op, g, p in zip((max, min), row["guest_edge"], projected, strict=True))
    if lo > hi:
        raise ValueError(f"Visit {row['index']} disagrees with the independent edge fit")
    row["edge_half_cpu_clocks"] = [str(lo), str(hi)]
    row["witness_residual_bounds"] = residuals
    # Keep absolute slot indices here. Distant occurrences of the
    # same periodic slot need independent evidence before comparison.
    slot = lo // 3
    row["closed_slot"] = slot if hi // 3 == slot and row["classification"] == 2 else None
    opening = row["opening"][2]
    stamps = (row["entry"], *row["interior"], row["terminal"], row["drain"])
    taps = tuple(delta(stamp, opening) for stamp in stamps)
    row["tap_brackets_cpu_clocks"] = [[2 * t - row["half"], 2 * t - row["half"] + 1] for t in taps]
    phase = row["phase"]
    if row["classification"] == 2:
        row["ordinary_reference"] = predict_excess((lo, hi), phase)
    if row["classification"] == 2 and row["arm"] == 0 and verify_ordinary:
        predicted = row["ordinary_reference"]
        row["ordinary_expected"] = predicted
        if predicted is not None:
            timing_ok = (taps[2] == (91 + row["half"] + 480 + predicted) // 2 if double_edge
                         else timing_matches(phase, row["half"], row["clocks"], taps, predicted, second_tap))
            if not timing_ok:
                raise ValueError(f"Visit {row['index']} contradicts the ordinary resolved fetch window")


def second_aperture(row, group, training):
    lo, hi = tuple(map(Fraction, row["edge_half_cpu_clocks"]))
    interval = lo + 4 * group["period"] + training.rates[0], hi + 4 * group["period"] + training.rates[1]
    opening = row["opening"][2]
    # The absolute caller's usual saved BANK slots contain the two
    # later Count taps in this body. Leave their endpoint halves open.
    pre, post = (2 * delta(t, opening) - row["half"] for t in (row["warm"], row["requested_count"]))
    if not 2 * (pre + 1) < interval[0] <= interval[1] < 2 * post:
        raise ValueError(f"Visit {row['index']} does not isolate the second opportunity")
    row["second_edge_half_cpu_clocks"] = list(map(str, interval))
    row["second_tap_brackets_cpu_clocks"] = [[pre, pre + 1], [post, post + 1]]
    store_cost = (0, 3, 9)[row["arm"]]
    total = row["clocks"] - BASELINE[row["arm"]] - 30 * (156 - 28)
    first_min = row["tap_brackets_cpu_clocks"][2][0] - 91 - 480 - store_cost
    candidates = []
    fixed = predict_excess(tuple(t - 2 * store_cost for t in interval), PHASE)
    for first in (first_min, first_min + 1):
        ordinary = row.get("ordinary_expected")
        if ordinary is not None and first != ordinary:
            continue
        shifted = predict_excess(tuple(t - 2 * (store_cost + first) for t in interval), PHASE)
        candidates.append(dict(first=first, measured_second=total - first, fixed=fixed, shifted=shifted))
    if not candidates:
        raise ValueError(f"Visit {row['index']} has inconsistent first-opportunity brackets")
    row["second_candidates"] = candidates
    row["second_shifted_match"] = unanimous_match(candidates, "shifted")
    row["second_fixed_match"] = unanimous_match(candidates, "fixed")


def unanimous_match(candidates, key):
    if any(c[key] is None for c in candidates):
        return None
    choices = {c[key] == c["measured_second"] for c in candidates}
    return choices.pop() if len(choices) == 1 else None


def compare_rows(first, second, kind):
    a, b = (tuple(map(Fraction, r["edge_half_cpu_clocks"])) for r in (first, second))
    overlap = max(a[0], b[0]) <= min(a[1], b[1])
    resolved = overlap and first["closed_slot"] is not None and first["closed_slot"] == second["closed_slot"]
    reference = first["ordinary_reference"]
    matched_ordinary = resolved and reference is not None and reference == second["ordinary_reference"]
    return dict(kind=kind, index=[first["index"], second["index"]],
                closed_slot=first["closed_slot"] if resolved else None,
                overlap=overlap, ordinary_reference=reference if matched_ordinary else None,
                signed_excess=first["excess_clocks"] - second["excess_clocks"] if resolved else None)


def analyze(packet):
    group, = packet["groups"]
    double_edge = packet["opportunities"] == 2
    capacity = DOUBLE_CAPACITY if double_edge else CAPACITY
    if (packet["flags"] or group["flags"] or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != capacity or len(group["training"]) != MARKERS
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"SPM1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    by_key = {}
    for row in group["rows"]:
        verify_row(row, group, packet["profile"], capacity)
        locate(row, group, training, double_edge)
        if double_edge:
            second_aperture(row, group, training)
        by_key[row["slot"], row["arm"], row["automatic"]] = row
    if double_edge:
        return
    for row in group["rows"]:
        control = by_key[SLOTS, row["arm"], row["automatic"]]
        if control["clocks"] != BASELINE[row["arm"]]:
            raise ValueError(f"Visit {control['index']} failed quiet timing")
        row["quiet_index"] = control["index"]
        row["excess_clocks"] = row["clocks"] - control["clocks"]
    pairs = []
    for slot in range(SLOTS):
        for arm in range(len(ARMS)):
            pairs.append(compare_rows(by_key[slot, arm, 0], by_key[slot, arm, 1], "paused-minus-enabled"))
        for automatic in (0, 1):
            pairs.append(compare_rows(by_key[slot, 2, automatic], by_key[slot, 1, automatic], "imem-minus-dmem"))
            for arm in (1, 2):
                pairs.append(compare_rows(by_key[slot, arm, automatic], by_key[slot, 0, automatic],
                                          f"{ARMS[arm]}-minus-quiet"))
    packet["pairs"] = pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guards and refit the independent clock")
    args = parser.parse_args()
    packets = []
    for path in args.paths:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                analyze(packet)
        except ValueError as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
