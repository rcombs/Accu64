#!/usr/bin/env python3
"""Decode SPA1 and compare only independently located SP fetch apertures."""

import argparse
from collections import defaultdict
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct
import sys

from check_ifetch_sp_local_strobe import MARK, MARKERS, constraint, delta, read_marker, signed, triplets
from check_pi_read_admission import passing_result
from ros_slot_fit import Clock
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
GROUP = Struct(">9IiHBBiHBB")
VISIT = Struct(">41I")
WITNESSES = 4
SLOTS, PHASES = 30, 6
ROWS = 2 * (SLOTS + PHASES)
ROW_SIZE = VISIT.size + WITNESSES * MARK.size
GROUP_SIZE = GROUP.size + MARKERS * MARK.size + ROWS * ROW_SIZE
PROFILES = (0x7C, 0x80)
RI_BANK, RI_ENABLE = 1 << 16, 1 << 17
BAD_APERTURE = 0x10000
LAUNCH_BIAS = (0, 2, 1)
TAPS = ("entry", "first", "second", "terminal", "drain")


def markers(data, offset, count):
    return [read_marker(MARK.unpack_from(data, offset + i * MARK.size), i) for i in range(count)]


def decode_row(data, offset, index, witnesses=None):
    w = VISIT.unpack_from(data, offset)
    return dict(index=index, opening=w[:3], closing=w[3:6], warm=w[6], requested_count=w[7],
                ri_after=w[9], interior=(w[10], w[12]), prime=w[11], entry=w[13],
                drain=w[14], tag=w[15], vi=w[16], complete=w[17], guard=w[18:22],
                flags=w[22], slot=w[23], automatic=w[24], phase=w[25], half=w[26], clocks=w[27],
                terminal=w[28], target=w[29], line=w[30], ri_before=w[31], ri_restored=w[32],
                restore_count=w[33:35], guard_line=w[35], plan=tuple(map(signed, w[36:38])),
                guest_edge=tuple(map(signed, w[38:40])), classification=w[40],
                witnesses=markers(data, offset + VISIT.size, WITNESSES) if witnesses is None else witnesses)


def decode_group(data, offset):
    h, leap, period, ri, base, origin, trained, count, flags, *rates = GROUP.unpack_from(data, offset)
    if trained > MARKERS or count > ROWS:
        raise ValueError("Invalid SPA1 visit count")
    marker_start = offset + GROUP.size
    row_start = marker_start + MARKERS * MARK.size
    return dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=flags,
                training=markers(data, marker_start, trained),
                rows=[decode_row(data, row_start + i * ROW_SIZE, i) for i in range(count)],
                rates=rates)


def decode(data):
    magic, version, profile, flags, count, elapsed, *restored = HEADER.unpack_from(data)
    if (magic != 0x53504131 or version not in (1, 2) or profile not in PROFILES or count > 2 or
            (version == 1 and flags & BAD_APERTURE)):
        raise ValueError("Invalid SPA1 header")
    if len(data) != HEADER.size + count * GROUP_SIZE:
        raise ValueError("Invalid SPA1 packet size")
    return dict(version=version, profile=profile, flags=flags, elapsed=elapsed, restored=restored,
                groups=[decode_group(data, HEADER.size + i * GROUP_SIZE) for i in range(count)])


def train(group):
    base, period = group["base"], group["period"]
    previous, line = base, 0
    fitting, held = [], []

    def assign_line(stamp):
        nonlocal previous, line
        age = delta(stamp, previous)
        steps = (age + period // 2) // period
        if abs(age - steps * period) > 384:
            raise ValueError("Training marker ordinal is ambiguous")
        line += steps
        previous = stamp

    for mark in group["training"]:
        if not mark["stage"]:
            raise ValueError("Training marker is incomplete")
        for _, _, hi in mark["pre"]:
            assign_line(hi)
        cut = constraint(mark, line + 1, base, period)
        (held if mark["withheld"] else fitting).append(cut)
        for _, _, hi in mark["post"]:
            assign_line(hi)
    clock = Clock(fitting)
    for line, lo, hi in held:
        a, b = clock.at(line)
        if lo is not None and b < lo or hi is not None and a > hi:
            raise ValueError(f"Withheld marker at {line} misses the training projection")
    return clock


def aperture(interval):
    """Return the RCP slot only if the whole interval is in the same slot."""
    first, last = interval
    return first // 3 % 20 if first // 3 == last // 3 else None


def predict_excess(interval, phase):
    """Grade a closed edge bound against the open-left SP return windows."""
    lo, hi = interval
    # Shift (-3, 3] and (21, 24] to (0, 6] and (24, 27] before wrapping.
    first = (lo - 2 * LAUNCH_BIAS[phase % 3] + 3) % 60
    last = first + (hi - lo)
    if 0 < first <= last <= 6 or 24 < first <= last <= 27:
        return 3
    if last == 0 or 6 < first <= last <= 24 or 27 < first <= last <= 60:
        return 0
    return None


def timing_matches(phase, half, clocks, taps, excess, second_tap=16):
    """Check the complete duration and localize the delay after tap 8."""
    bias = LAUNCH_BIAS[phase % 3]
    elapsed = (0, 240, 30 * second_tap + excess, 840 + excess, 1140 + excess)
    expected = tuple((89 + bias + half + cut) // 2 for cut in elapsed)
    return clocks == 1232 + bias + excess and taps == expected


def witness_interval(group, row, period_half, rates):
    """Refine the stored prelaunch bound with each visit's enabled witnesses."""
    line = row["line"]
    interval = row["plan"]
    residuals = []
    for m in row["witnesses"]:
        if not m["stage"]:
            raise ValueError(f"Visit {row['index']} has an incomplete witness")
        ordinal = (4 * delta(m["pre"][-1][2], group["base"]) + period_half / 2) // period_half + 1
        _, lo, hi = constraint(m, ordinal, group["base"], group["period"])
        drift_lo, drift_hi = sorted(rate * (line - ordinal) for rate in rates)
        lo = None if lo is None else lo + drift_lo
        hi = None if hi is None else hi + drift_hi
        residuals.append((None if lo is None else str(lo - row["plan"][1]),
                          None if hi is None else str(hi - row["plan"][0])))
        interval = (interval[0] if lo is None else max(interval[0], lo),
                    interval[1] if hi is None else min(interval[1], hi))
    if interval[0] > interval[1]:
        raise ValueError(f"Visit {row['index']} has incompatible enabled witnesses")
    return interval, residuals


def analyze(group, profile, version=1):
    rows = group["rows"]
    if group["flags"] & ~BAD_APERTURE or len(rows) != ROWS:
        raise ValueError(f"Incomplete SPA1 waveform {group['horizontal']:#x}, flags {group['flags']:#x}")
    base, period = group["base"], group["period"]
    training = train(group)
    period_half = 4 * period + sum(training.rates) / 2

    for r in rows:
        order = ROWS - 1 - r["index"] if profile == PROFILES[1] else r["index"]
        slot, arm = divmod(order, 2)
        clocks, left, right = triplets(r["opening"] + r["closing"])
        phase = 2 * (delta(r["opening"][2], group["origin"]) % 3) + left
        ri = group["ri"] & ~(RI_BANK | (0 if r["automatic"] else RI_ENABLE))
        if (r["slot"], r["automatic"], r["phase"], r["half"], r["clocks"]) != (
                slot, 1 - arm, slot % PHASES, left, clocks) or r["phase"] != phase:
            raise ValueError(f"Visit {r['index']} did not realize the requested schedule")
        if r["ri_before"] != (ri | RI_BANK) or (r["ri_after"] & ~RI_BANK) != ri or (
                r["ri_restored"] ^ group["ri"]) & ~RI_BANK:
            raise ValueError(f"Visit {r['index']} has inconsistent refresh readbacks")
        if r["opening"][2] != r["target"] or not r["complete"] or r["flags"] & ~BAD_APERTURE:
            raise ValueError(f"Visit {r['index']} failed its guest checks")
        lower, upper, opened, written = r["guard"]
        resume_lo, resume_hi = r["restore_count"]
        if not (0 < delta(upper, lower) <= 160 and delta(upper, lower) <= delta(opened, lower) < 512
                and delta(opened, lower) <= delta(written, lower) <= 600
                and delta(r["closing"][2], written) < delta(resume_lo, written) <= delta(resume_hi, written)
                and r["guard_line"] < r["line"]):
            raise ValueError(f"Visit {r['index']} has an invalid guard bracket")
        if not r["automatic"] and delta(resume_hi, opened) > 140625:
            raise ValueError(f"Visit {r['index']} exceeded its three millisecond pause")
        for m in r["witnesses"][:2]:
            if delta(lower, m["post"][-1][2]) >= (1 << 31):
                raise ValueError(f"Visit {r['index']} has an overlapping pre-guard witness")
        for m in r["witnesses"][2:]:
            if delta(m["pre"][0][0], resume_hi) >= (1 << 31):
                raise ValueError(f"Visit {r['index']} has an overlapping post-restore witness")
        if r["classification"] != (2 if slot < SLOTS else 1):
            raise ValueError(f"Visit {r['index']} has an invalid edge classification")
        origin = 4 * (delta(r["opening"][2], base) - r["line"] * period) + 2 * left
        projected, r["witness_residual_bounds"] = witness_interval(group, r, period_half, training.rates)
        interval = tuple(op(edge, other - origin) for op, edge, other in
                         zip((max, min), r["guest_edge"], projected, strict=True))
        if interval[0] > interval[1]:
            raise ValueError(f"Visit {r['index']} guest projection excludes the independent refit")
        r["edge"] = tuple(map(str, interval))
        r["resolved_slot"] = aperture(interval) if r["classification"] == 2 else None
        r["aligned_edge"] = tuple(str(x - 2 * LAUNCH_BIAS[phase % 3]) for x in interval)
        r["closing_half"] = right
        r["tap_intervals"] = {}
        taps = tuple(delta(stamp, r["opening"][2]) for stamp in
                     (r["entry"], *r["interior"], r["terminal"], r["drain"]))
        for name, tap in zip(TAPS, taps, strict=True):
            early = 2 * tap - left
            r["tap_intervals"][name] = (early, early + 1)
        r["residual"] = clocks - (1232 + LAUNCH_BIAS[phase % 3])
        r["expected_excess"] = predicted = predict_excess(interval, phase) if slot < SLOTS else 0
        r["timing_match"] = None if predicted is None else timing_matches(phase, left, clocks, taps, predicted)
        if version == 2:
            expected_guest = predict_excess(r["guest_edge"], phase) if slot < SLOTS else None
            r["guest_expected_excess"] = expected_guest
            guest_failed = expected_guest is not None and not timing_matches(phase, left, clocks, taps, expected_guest)
            if guest_failed != bool(r["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {r['index']} has an inconsistent guest aperture verdict")

    if bool(group["flags"] & BAD_APERTURE) != any(r["flags"] & BAD_APERTURE for r in rows):
        raise ValueError("SPA1 waveform flags disagree with its visits")

    pairs = []
    by_slot = {(r["slot"], r["automatic"]): r for r in rows}
    for slot in range(SLOTS + PHASES):
        enabled, paused = by_slot[slot, 1], by_slot[slot, 0]
        a, b = (tuple(map(Fraction, r["edge"])) for r in (enabled, paused))
        gap = max(Fraction(0), max(a[0], b[0]) - min(a[1], b[1]))
        same = enabled["resolved_slot"] is not None and enabled["resolved_slot"] == paused["resolved_slot"]
        pairs.append(dict(slot=slot, phase=slot % PHASES, enabled_edge=enabled["edge"], paused_edge=paused["edge"],
                          gap=str(gap), common_slot=enabled["resolved_slot"] if same else None,
                          enabled=enabled["residual"], paused=paused["residual"],
                          enabled_expected=enabled["expected_excess"], paused_expected=paused["expected_excess"]))
    group["period_cpu"] = [str((4 * period + x) / 2) for x in training.rates]
    group["pairs"] = pairs


def resolved_contrasts(packets):
    apertures = defaultdict(lambda: ([], []))
    for packet in packets:
        for group in packet["groups"]:
            for row in group["rows"]:
                if row["resolved_slot"] is None:
                    continue
                key = group["horizontal"], row["phase"], row["resolved_slot"]
                apertures[key][1 - row["automatic"]].append(dict(
                    packet=packet["path"], profile=packet["profile"], index=row["index"],
                    edge=row["edge"], excess=row["residual"]))
    return [dict(horizontal=h, phase=phase, rcp_slot=slot, enabled=enabled, paused=paused)
            for (h, phase, slot), (enabled, paused) in sorted(apertures.items()) if enabled and paused]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", metavar="PACKET", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true", help="require complete passing packets and refit the clock")
    args = parser.parse_args()
    packets = []
    failures = []
    for path in args.packets:
        data = path.read_bytes()
        mailbox = None
        if data[:4] != b"SPA1":
            mailbox, data = decode_mailbox(data)
        packet = decode(data)
        if args.check:
            if packet["flags"] & ~BAD_APERTURE or len(packet["groups"]) != 2 or (mailbox and (
                    mailbox["status"] or mailbox["id"] != 1457 or mailbox["parameter"] != packet["profile"] or
                    passing_result(mailbox) != (packet["flags"] == 0))):
                parser.error(f"{path}: unsuccessful SPA1 result ({packet['flags']:#x})")
            try:
                if bool(packet["flags"] & BAD_APERTURE) != any(g["flags"] & BAD_APERTURE for g in packet["groups"]):
                    raise ValueError("SPA1 packet flags disagree with the waveforms")
                for group, horizontal in zip(packet["groups"], (3093, 0x7FF), strict=True):
                    if group["horizontal"] != horizontal or group["leap"] != (horizontal << 16 | horizontal):
                        raise ValueError("Unexpected horizontal waveform")
                    analyze(group, packet["profile"], packet["version"])
                    failures.extend(dict(packet=str(path), horizontal=horizontal, visit=r["index"],
                                         enabled=bool(r["automatic"]), edge=r["aligned_edge"],
                                         expected=r["expected_excess"], observed=r["residual"])
                                    for r in group["rows"] if r["timing_match"] is False)
            except ValueError as error:
                parser.error(f"{path}: {error}")
        packets.append(dict(path=str(path), mailbox=mailbox, **packet))
    output = {"packets": packets}
    if args.check:
        output["resolved_contrasts"] = resolved_contrasts(packets)
        output["timing_failures"] = failures
    json.dump(output, sys.stdout, indent=2)
    print()
    if failures:
        parser.exit(1, f"SPA1: {len(failures)} resolved timing mismatches\n")


if __name__ == "__main__":
    main()
