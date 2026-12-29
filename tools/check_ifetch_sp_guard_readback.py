#!/usr/bin/env python3
"""Decode SGR1 refresh write and readback intervals from both cold orders."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, MARK, MARKERS, RI_BANK, RI_ENABLE, ROW_SIZE, SLOTS,
    decode_row, delta, markers, timing_matches, train, triplets, witness_interval,
)
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0x118, 0x119
LAYOUT_V1, EXTRA_V1 = Struct(">4I"), Struct(">25I")
LAYOUT, EXTRA = Struct(">6I"), Struct(">27I")
CASES = [(gap, "refresh", False) for gap in range(5)] + [
    (0, "select", False), (0, "width", False), (0, "none", False),
    (0, "refresh", True), (4, "refresh", True),
]
FIRST_BAD, SECOND_BAD = 0x20000, 0x40000
TIMING_BAD = 0x10000
GRADE_FILE = "ifetch_sp_guard_grades.inc"


def decode(data):
    mailbox = None
    if data[:4] != b"SGR1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if magic != 0x53475231 or version not in (1, 2, 3) or groups != 1 or profile not in (FIRST, LAST):
        raise ValueError("Invalid SGR1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SGR1 selector disagree")
    layout, extra = (LAYOUT_V1, EXTRA_V1) if version == 1 else (LAYOUT, EXTRA)
    arms = 8 if version == 1 else 2 * len(CASES)
    stride = ROW_SIZE + extra.size
    code, store, immediate, spaced, *registers = layout.unpack_from(data, HEADER.size)
    group_at = HEADER.size + layout.size
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, group_at)
    marker_at = group_at + GROUP.size
    row_at = marker_at + MARKERS * MARK.size
    if trained > MARKERS or count > 6 * arms or len(data) != row_at + count * stride:
        raise ValueError("Invalid SGR1 packet dimensions")
    rows = []
    for index in range(count):
        at = row_at + index * stride
        r = decode_row(data, at, index)
        tap = extra.unpack_from(data, at + ROW_SIZE)
        if version == 1:
            mode, cause, mi, guard = tap[19], tap[20:22], tap[22:24], tap[24]
            gap, port, cold = 4 if mode & 2 else 0, "refresh", bool(mode & 4)
            first = (tap[8], tap[9]) if gap else (tap[6], tap[7])
            second, words = tap[11:13], (tap[10], tap[13])
            sampled_edge, enabled, poll_open, poll_last = tap[14:16], *tap[16:19]
            close, first_clocks = (), None
        else:
            mode, cause, mi, guard = tap[20], tap[21:23], tap[23:25], tap[25]
            if not 0 <= mode < arms:
                raise ValueError(f"Invalid SGR1 visit mode {mode}")
            gap, port, cold = CASES[mode // 2]
            first, second, words = (tap[7], tap[8]), tap[12:14], (tap[11], tap[14])
            sampled_edge, enabled, poll_open, poll_last = tap[15:17], *tap[17:20]
            close, first_clocks = tap[8:11], tap[26]
        phases = tap[2:5]
        half = delta(phases[1], phases[0]) - 1
        observed_phase = 2 * (delta(phases[2], origin) % 3) + half if half in (0, 1) else None
        if guard & ~(FIRST_BAD | SECOND_BAD):
            first_bad = "guard setup, phase, or interior deadline"
        else:
            first_bad = next((name for bit, name in (
                (FIRST_BAD, "first readback"), (SECOND_BAD, "second readback"),
                (0xffffffff, "body, recovery, or witness"),
            ) if r["flags"] & bit), None)
        r.update(mode=mode, enabled=enabled, expected_enabled=tap[0], cold=cold, gap=gap, port=port,
                 spaced=bool(gap), planned_write=tap[0] & ~RI_ENABLE, sampled_edge=sampled_edge,
                 poll_open=poll_open, poll_last=poll_last,
                 cold_requested=tap[1], guard_phase=observed_phase, guard_half=half, guard_open=phases,
                 sw=tap[5:7], first=first, second=second, first_pc=immediate + 8 * gap,
                 first_close=close, first_clocks=first_clocks, words=words, cause=cause, mi=mi,
                 guard_flags=guard, first_bad=first_bad)
        if tap[6]:
            r["first_after_sw"] = [delta(t, tap[6]) for t in first]
            r["second_after_sw"] = [delta(t, tap[6]) for t in second]
        if close and close[0]:
            r["use_pc"] = r["first_pc"] + 4
            r["first_close_pc"] = r["first_pc"] + 8
            r["return_phase"] = (observed_phase + first_clocks) % 6 if observed_phase is not None else None
            if (not cold and observed_phase is not None and delta(tap[6], phases[2]) == (9 + half) // 2
                    and delta(first[0], tap[6]) == gap):
                r["store_slot_phase"] = (observed_phase + 7) % 6
                r["load_slot_phase"] = (observed_phase + 10 + 2 * gap) % 6 if port != "none" else None
        rows.append(r)
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, marker_at, trained))
    packet = dict(version=version, profile=profile, flags=flags, elapsed=elapsed, saved=saved,
                  code=code, store=store, immediate=immediate, spaced=spaced, registers=registers,
                  arms=arms, group=group, mailbox=mailbox)
    if version == 3:
        apply_references(packet)
    return packet


def references():
    directory = Path(__file__).resolve().parent
    path = directory / GRADE_FILE
    if not path.is_file():
        path = directory.parent / "src/icache" / GRADE_FILE
    table = {}
    for line in path.read_text().splitlines():
        if line.startswith("SGR_GRADE("):
            case, *values = map(int, line.split("(", 1)[1].split(")", 1)[0].split(","))
            table[case] = values[:3], values[3:]
    return table


def apply_references(packet):
    by_mode = {(r["phase"], r["mode"]): r for r in packet["group"]["rows"]}
    table = references()
    for phase in range(6):
        for case, (automatic, difference) in table.items():
            paused, twin = (by_mode.get((phase, 2 * case + arm)) for arm in (0, 1))
            if paused is None or twin is None or not paused["first_close"][0] or not twin["first_close"][0]:
                continue
            paused.update(expected_clocks=difference[phase % 3],
                          observed_clocks=paused["first_clocks"] - twin["first_clocks"])
            twin.update(expected_clocks=automatic[phase % 3], observed_clocks=twin["first_clocks"])


def check(packet, allow_timing=False):
    group = packet["group"]
    rows = group["rows"]
    arms = packet["arms"]
    count = 6 * arms
    allowed = TIMING_BAD if allow_timing and packet["version"] == 3 else 0
    if (packet["flags"] | group["flags"]) & ~allowed or len(rows) != count:
        raise ValueError(f"SGR1 flags 0x{packet['flags']:x} and {len(rows)}/{count} visits")
    if packet["mailbox"] and passing_result(packet["mailbox"]["result"]) == bool(packet["flags"]):
        raise ValueError("SGR1 guest verdict disagrees with its packet flags")
    if (packet["store"] + 12 != packet["immediate"] or packet["immediate"] % 32 or
            packet["spaced"] != packet["immediate"] + 32):
        raise ValueError("SGR1 store and readback cache lines changed")
    training = train(group)
    period_half = 4 * group["period"] + sum(training.rates) / 2
    for r in rows:
        i = count - 1 - r["index"] if packet["profile"] == LAST else r["index"]
        phase, mode = divmod(i, arms)
        cold = bool(mode & 4) if packet["version"] == 1 else CASES[mode // 2][2]
        if (r["mode"], r["phase"], r["guard_phase"], r["automatic"], r["cold_requested"], r["slot"]) != (
                mode, phase, phase, mode & 1, cold, SLOTS + phase):
            raise ValueError(f"Visit {r['index']} missed its Count phase or treatment")
        expected = (group["ri"] | RI_BANK) & ~(0 if r["automatic"] else RI_ENABLE)
        first_expected = expected
        if packet["version"] >= 2:
            select, width = packet["registers"]
            first_expected = {"refresh": expected, "select": select, "width": width, "none": 0}[r["port"]]
            elapsed, _, first_half = triplets(r["guard_open"] + r["first_close"])
            if r["first_clocks"] != elapsed:
                raise ValueError(f"Visit {r['index']} missed its first Count closing triplet")
            r["first_half"] = first_half
            if packet["version"] == 3 and not r["cold"] and (
                    delta(r["sw"][0], r["guard_open"][2]) != 1 or
                    delta(r["sw"][1], r["guard_open"][2]) != (9 + r["guard_half"]) // 2 or
                    delta(r["first"][0], r["sw"][1]) != r["gap"]):
                raise ValueError(f"Visit {r['index']} missed its hot write or read opening")
        mismatch = r.get("expected_clocks") != r.get("observed_clocks")
        if mismatch != bool(r["flags"] & TIMING_BAD):
            raise ValueError(f"Visit {r['index']} has an inconsistent readback timing verdict")
        if (r["flags"] & ~allowed or r["words"] != (first_expected, expected) or r["ri_before"] != expected or
                r["enabled"] != (group["ri"] | RI_BANK) or
                r["expected_enabled"] != r["enabled"] or r["poll_last"] != r["enabled"] or
                r["ri_after"] & ~RI_BANK != expected & ~RI_BANK or
                (r["ri_restored"] ^ group["ri"]) & ~RI_BANK or
                (r["cause"][0] ^ r["cause"][1]) & ~0x400 or (r["mi"][0] ^ r["mi"][1]) & ~8):
            raise ValueError(f"Visit {r['index']} failed its readback, restoration, or context checks")
        lower, upper, opened, written = r["guard"]
        first_lo, first_hi = [delta(t, written) for t in r["first"]]
        second_lo, second_hi = [delta(t, written) for t in r["second"]]
        if (r["sw"] != (opened, written) or r["sampled_edge"] != (lower, upper) or
                not 0 < delta(upper, lower) <= 160 or delta(upper, r["poll_open"]) >= 9375 or
                not delta(upper, lower) <= delta(opened, lower) < 512 or
                not 0 <= first_lo < first_hi < second_lo <= second_hi or second_lo < 64 or
                delta(r["second"][1], lower) > 600):
            raise ValueError(f"Visit {r['index']} had an invalid guard or tap bracket")
        if (not r["complete"] or r["classification"] != 1 or r["opening"][2] != r["target"] or
                r["guard_line"] >= r["line"] or delta(r["restore_count"][1], opened) > 140625):
            raise ValueError(f"Visit {r['index']} did not complete its quiet worker and recovery")
        clocks, left, right = triplets(r["opening"] + r["closing"])
        opening = r["opening"][2]
        measured_phase = 2 * (delta(opening, group["origin"]) % 3) + left
        taps = tuple(delta(t, opening) for t in (r["entry"], *r["interior"], r["terminal"], r["drain"]))
        if (r["half"], r["clocks"], r["phase"]) != (left, clocks, measured_phase) or not timing_matches(
                phase, left, clocks, taps, 0):
            raise ValueError(f"Visit {r['index']} missed its quiet worker timing")
        projected, _ = witness_interval(group, r, period_half, training.rates)
        offset = 4 * (delta(opening, group["base"]) - r["line"] * group["period"]) + 2 * left
        lo = max(Fraction(r["guest_edge"][0]), projected[0] - offset)
        hi = min(Fraction(r["guest_edge"][1]), projected[1] - offset)
        if not 2 * clocks + 8 < lo <= hi:
            raise ValueError(f"Visit {r['index']} had no independent quiet interval")
        r["edge"] = [str(lo), str(hi)]
        r["close_half"] = right


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true", help="require a passing and complete SGR1 scope")
    parser.add_argument("--allow-timing-mismatch", action="store_true",
                        help="with --check, verify complete emulator captures with timing misses")
    args = parser.parse_args()
    results = []
    for path in args.packets:
        try:
            result = decode(path.read_bytes())
            if args.check:
                check(result, args.allow_timing_mismatch)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        results.append(dict(result, path=str(path)))
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
