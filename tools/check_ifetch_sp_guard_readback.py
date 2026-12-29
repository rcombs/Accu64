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
LAYOUT, EXTRA = Struct(">4I"), Struct(">25I")
ARMS, ROWS = 8, 48
STRIDE = ROW_SIZE + EXTRA.size
FIRST_BAD, SECOND_BAD = 0x20000, 0x40000


def decode(data):
    mailbox = None
    if data[:4] != b"SGR1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x53475231, 1, 1) or profile not in (FIRST, LAST):
        raise ValueError("Invalid SGR1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SGR1 selector disagree")
    code, store, immediate, spaced = LAYOUT.unpack_from(data, HEADER.size)
    group_at = HEADER.size + LAYOUT.size
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, group_at)
    marker_at = group_at + GROUP.size
    row_at = marker_at + MARKERS * MARK.size
    if trained > MARKERS or count > ROWS or len(data) != row_at + count * STRIDE:
        raise ValueError("Invalid SGR1 packet dimensions")
    rows = []
    for index in range(count):
        at = row_at + index * STRIDE
        r = decode_row(data, at, index)
        tap = EXTRA.unpack_from(data, at + ROW_SIZE)
        spaced_arm, cold = bool(tap[19] & 2), bool(tap[19] & 4)
        first = (tap[8], tap[9]) if spaced_arm else (tap[6], tap[7])
        second = tap[11:13]
        phases = tap[2:5]
        half = delta(phases[1], phases[0]) - 1
        observed_phase = 2 * (delta(phases[2], origin) % 3) + half if half in (0, 1) else None
        guard = tap[24]
        if guard & ~(FIRST_BAD | SECOND_BAD):
            first_bad = "guard setup, phase, or interior deadline"
        else:
            first_bad = next((name for bit, name in (
                (FIRST_BAD, "first readback"), (SECOND_BAD, "second readback"),
                (0xffffffff, "body, recovery, or witness"),
            ) if r["flags"] & bit), None)
        r.update(mode=tap[19], enabled=tap[16], expected_enabled=tap[0], cold=cold, spaced=spaced_arm,
                 planned_write=tap[0] & ~RI_ENABLE, sampled_edge=tap[14:16],
                 poll_open=tap[17], poll_last=tap[18],
                 cold_requested=tap[1], guard_phase=observed_phase, guard_half=half, guard_open=phases,
                 sw=tap[5:7], first=first, second=second, first_pc=spaced if spaced_arm else immediate,
                 words=(tap[10], tap[13]), cause=tap[20:22], mi=tap[22:24], guard_flags=guard, first_bad=first_bad)
        if tap[6]:
            r["first_after_sw"] = [delta(t, tap[6]) for t in first]
            r["second_after_sw"] = [delta(t, tap[6]) for t in second]
        rows.append(r)
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, marker_at, trained))
    return dict(profile=profile, flags=flags, elapsed=elapsed, saved=saved, code=code, store=store,
                immediate=immediate, spaced=spaced, group=group, mailbox=mailbox)


def check(packet):
    group = packet["group"]
    rows = group["rows"]
    if packet["flags"] or group["flags"] or len(rows) != ROWS:
        raise ValueError(f"SGR1 flags 0x{packet['flags']:x} and {len(rows)}/{ROWS} visits")
    if packet["mailbox"] and not passing_result(packet["mailbox"]["result"]):
        raise ValueError("SGR1 guest verdict failed")
    if (packet["store"] + 12 != packet["immediate"] or packet["immediate"] % 32 or
            packet["spaced"] != packet["immediate"] + 32):
        raise ValueError("SGR1 store and readback cache lines changed")
    training = train(group)
    period_half = 4 * group["period"] + sum(training.rates) / 2
    for r in rows:
        i = ROWS - 1 - r["index"] if packet["profile"] == LAST else r["index"]
        phase, mode = divmod(i, ARMS)
        if (r["mode"], r["phase"], r["guard_phase"], r["automatic"], r["cold_requested"], r["slot"]) != (
                mode, phase, phase, mode & 1, bool(mode & 4), SLOTS + phase):
            raise ValueError(f"Visit {r['index']} missed its Count phase or treatment")
        expected = (group["ri"] | RI_BANK) & ~(0 if r["automatic"] else RI_ENABLE)
        if (r["flags"] or r["words"] != (expected, expected) or r["ri_before"] != expected or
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
    args = parser.parse_args()
    results = []
    for path in args.packets:
        try:
            result = decode(path.read_bytes())
            if args.check:
                check(result)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        results.append(dict(result, path=str(path)))
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
