#!/usr/bin/env python3
"""Reconstruct the SML1 v5 BANK clock and compare short and repeated visits."""

import argparse
from collections import Counter
from math import ceil
from pathlib import Path
from struct import Struct

from check_ifetch_sp_local_strobe import MARK, constraint, read_marker, triplets
from check_ri_missed_bank import clip
from ros_slot_fit import Clock
from scope_mailbox import decode

HEADER = Struct(">25I")
RUN = Struct(">32I")
WORDS = Struct(">8I")
CLOCK = Struct(">2I4i")
STALLS = Struct(">9I")
VARIANT = Struct(">4B")
PERIOD = 2979
BIAS = (0, 2, 1)
ARMS = ("alu", "store", "load", "mixed")
QUIET = 0xFFFFFFFF


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def stride(arm):
    return 480 + (9 if arm & 1 else 0) + (27 if arm & 2 else 0)


def clock_for(before, after, bank):
    base = prior = before[0]["pre"][0][0]
    rank = 0
    bounds = []

    def label(lo, hi):
        nonlocal prior, rank
        elapsed = delta(hi, prior)
        steps = (elapsed + PERIOD // 2) // PERIOD
        if abs(elapsed - steps * PERIOD) > 384:
            raise ValueError("unresolved BANK rank")
        rank += steps
        prior = hi
        bounds.append((rank, 4 * (delta(lo, base) - rank * PERIOD) - 8,
                       4 * (delta(hi, base) - rank * PERIOD) + 8))

    def add_marker(mark):
        for lo, _, hi in mark["pre"]:
            label(lo, hi)
        bounds.append(constraint(mark, rank + 1, base, PERIOD))
        for lo, _, hi in mark["post"]:
            label(lo, hi)

    for mark in before:
        add_marker(mark)
    label(*bank)
    first_rank = rank + 1
    for mark in after:
        add_marker(mark)
    return Clock(bounds), base, first_rank, rank


def payload(arm, count):
    words = [0x5f217f64 ^ (i * 0x183d) for i in range(8)]
    loaded = words[5] if arm & 2 else 0x6211
    if arm & 1:
        words[1] = 0x9b6239d5
    return tuple(words), (loaded, (loaded * count) & 0xFFFFFFFF)


def read(path, check, scored=False):
    mailbox, raw = decode(path.read_bytes())
    header = HEADER.unpack_from(raw)
    magic, version, profile, flags = header[:4]
    expected, complete, size, clock_origin = header[16:20]
    if (magic, version, mailbox["id"], mailbox["parameter"]) != (0x534D4C31, 5, 1457, profile):
        raise ValueError(f"{path}: unexpected mailbox selector or packet version")
    if size != RUN.size + 8 * MARK.size + WORDS.size + CLOCK.size + STALLS.size:
        raise ValueError(f"{path}: invalid row size")
    variants = HEADER.size + complete * size
    if len(raw) != variants + complete * VARIANT.size:
        raise ValueError(f"{path}: invalid packet size")
    if check:
        assert not mailbox["status"] and not flags and expected == complete
        assert header[20:24] == (3093, 0x0c150c15, 525, 0)
        assert header[24] & 0x20000
        kind, value, lower, upper = mailbox["result"]
        assert kind == 8 and lower <= value <= upper
    rows = []
    for i in range(complete):
        offset = HEADER.size + i * size
        run = RUN.unpack_from(raw, offset)
        rotation, gap, guard_lead, reserved = VARIANT.unpack_from(raw, variants + i * VARIANT.size)
        phase, count, arm, bad, elapsed = run[1], run[3], run[4], run[5], run[6]
        age, span = run[30:32]
        bias = BIAS[phase % 3]
        quiet = 482 + bias + count * stride(arm)
        remainder = offset + RUN.size + 8 * MARK.size
        words = WORDS.unpack_from(raw, remainder)
        gpr = run[21], run[20]
        clock_offset = remainder + WORDS.size
        rank, after_rank, low, high, period_lo, period_hi = CLOCK.unpack_from(raw, clock_offset)
        stalls = STALLS.unpack_from(raw, clock_offset + CLOCK.size)
        row = dict(index=i, phase=phase, arm=arm, gap=gap, rotation=rotation, quiet=quiet,
                   extra=elapsed - quiet, elapsed=elapsed, bad=bad, count=count, age=age,
                   words=words, gpr=gpr, span=span, stalls=stalls, guest=(low, high))
        rows.append(row)
        if bad and not check:
            continue
        markers = [read_marker(MARK.unpack_from(raw, offset + RUN.size + m * MARK.size), m)
                   for m in range(8)]
        fit, base, first, after = clock_for(markers[:4], markers[4:], run[13:15])
        first += guard_lead
        total, half, _ = triplets(run[7:13])
        opening = 4 * delta(run[9], base) + 2 * half
        relative = 4 * PERIOD * first - opening
        lo, hi = (edge + relative for edge in fit.at(first))
        slot = ceil((lo - 2 * bias) / 3) - 260, ceil((hi - 2 * bias) / 3) - 260
        row.update(fit=fit, opening=opening, first=first, slot=slot)
        if check:
            assert not bad and rotation <= 1 and 1 <= gap <= 3 and not reserved
            assert (run[0], run[2], run[23], run[25]) == (0xa4001800, 0xa4001600, 0, 0)
            assert run[22] == 0x54bc and run[24] and payload(arm, count) == (words, gpr)
            assert (total, 2 * (delta(run[9], clock_origin) % 3) + half) == (elapsed, phase)
            assert 0 < delta(run[14], run[13]) <= (160 if guard_lead else 96)
            assert rank + 1 == first <= after_rank == after
            assert run[15] & 0x30000 == 0x30000 and not (run[15] ^ run[16]) & ~0x10000
            assert low <= lo <= hi <= high
            assert period_lo <= 4 * PERIOD + fit.rates[0] <= 4 * PERIOD + fit.rates[1] <= period_hi
            if span == QUIET:
                assert elapsed == quiet and lo > 2 * quiet
        if scored and span != QUIET:
            assert not bad and not (elapsed - quiet) % 3
            cost = (elapsed - quiet) // 3
            assert 0 <= cost <= 2 * span and (stalls[cost // 32] >> (cost % 32)) & 1
            assert all(not (stalls[n // 32] >> (n % 32)) & 1 for n in range(2 * span + 1, 288))
    return profile, flags, mailbox["result"], rows


def summary(profile, flags, result, rows):
    print(f"/{profile:x} {len(rows)} visits, flags {flags:#x}, verdict {result}")
    for arm in range(4):
        arm_rows = [r for r in rows if r["arm"] == arm]
        for span in sorted({r["span"] for r in arm_rows}):
            selection = [r for r in arm_rows if r["span"] == span]
            summary = Counter((r["bad"], r["extra"]) for r in selection)
            print(f"{ARMS[arm]} {span if span != QUIET else 'quiet'} "
                  f"{dict(sorted(summary.items()))}")
            for r in selection:
                if span == 1 and "slot" in r:
                    print(f"  {r['age']} p{r['phase']} move{r['rotation']} "
                          f"{r['slot']} guest {r['guest']} extra {r['extra']:+}")
                elif r["bad"]:
                    print(f"  {r['age']} p{r['phase']} trip {r['count']} "
                          f"payload {tuple(hex(x) for x in r['gpr'])} flags {r['bad']:#x}")


def window(slot, arm, gap, rotation, coupled):
    """Starting hypothesis from SMT1's isolated windows and adjacent pair."""
    store = 20 * (1 + rotation)
    if arm & 2:
        first = 20 * (gap + rotation) - 1 + (6 if arm & 1 else 0)
        after = first + 39
        if slot >= after:
            return 3 * ((slot - after) % 20 in (0, 1, 8))
        if coupled and arm == 3 and gap == 1 and slot >= store - 2:
            offset = slot - store
            if offset in (0, 26):
                return 6
            return 3 * (offset in (-2, -1, 13, 14, 24, 25, 32, 33))
        if slot >= first:
            return 3 * (slot < after - 1 and (slot - first) % 19 in (0, 1, 8))
    if arm & 1 and slot >= store - 1:
        offset = slot - store
        if offset < 26:
            return 3 * (offset in (-1, 0, 14))
        return 3 * ((offset - 26) % 20 in (0, 1, 8))
    return 3 * (slot % 20 in (0, 1, 8))


def trajectory(row, cost, carry=True):
    """Keep a common epoch and rate for all ranks, without using the observed duration."""
    fit = row["fit"]
    states = [(0, [*fit.lower, *reversed(fit.upper)])]
    finished = set()
    bias = 2 * BIAS[row["phase"] % 3]
    for rank in range(row["first"], row["first"] + row["span"] + 3):
        if not states:
            return finished
        origin = 4 * PERIOD * rank - row["opening"]
        upcoming = []
        for excess, cell in states:
            ages = [origin + rank * rate + epoch for rate, epoch in cell]
            lo, hi = min(ages), max(ages)
            finish = 2 * (row["quiet"] + excess)
            if hi >= finish:
                finished.add(excess)
            if lo > finish:
                continue
            if hi > finish:
                cell = clip(cell, rank, finish - origin, True)
                hi = finish
            shift = bias + (2 * excess if carry else 0)
            start = ceil((lo - shift) / 3)
            last = ceil((hi - shift) / 3)
            while start <= last:
                outcomes = cost(start - 260)
                end = start
                while end < last and cost(end + 1 - 260) == outcomes:
                    end += 1
                piece = cell
                if start > ceil((lo - shift) / 3):
                    piece = clip(piece, rank, 3 * (start - 1) + shift - origin, False)
                if end < last:
                    piece = clip(piece, rank, 3 * end + shift - origin, True)
                if piece:
                    upcoming.extend((excess + step, piece) for step in outcomes)
                start = end + 1
        states = upcoming
    raise ValueError("BANK trajectory failed to reach closure")


def compare(profile, rows, scored):
    summary = Counter()
    for row in rows:
        span, arm, gap, rotation = (row[k] for k in ("span", "arm", "gap", "rotation"))
        if span == QUIET or row["bad"]:
            continue
        if span == 1:
            first, last = row["slot"]
            predictions = [
                {window(i, arm, gap, rotation, coupled) for i in range(first, last + 1)}
                for coupled in (False, True)
            ]
        else:
            def run(coupled, carry):
                def cost(slot):
                    period = 2 * stride(arm) // 3
                    position = slot % period if slot >= 0 else slot
                    return (window(position, arm, gap, rotation, coupled),)
                return trajectory(row, cost, carry)
            predictions = [run(False, True), run(True, True), run(True, False)]
        if scored:
            admissible = {3 * k for k in range(2 * span + 1)
                          if (row["stalls"][k // 32] >> (k % 32)) & 1}
            assert predictions[1] <= admissible, (profile, row["index"], predictions[1], admissible)
            summary[span, ARMS[arm], "guest", "exact" if len(admissible) == 1 else "bounded"] += 1
        for label, predicted in zip(("independent", "adjacent", "no carry"), predictions):
            outcome = ("excludes" if row["extra"] not in predicted else
                       "exact" if len(predicted) == 1 else "ambiguous")
            summary[span, ARMS[arm], label, outcome] += 1
            if outcome == "excludes":
                print(f"/{profile:x} #{row['index']} {ARMS[arm]} gap {gap} move {rotation} "
                      f"{span} opportunities, slots {row['slot']}: {label} "
                      f"allows {sorted(predicted)}, observed {row['extra']}")
    for tag, count in sorted(summary.items()):
        print(*tag, count)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mailboxes", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--scored", action="store_true", help="require the guest's final admissible sets")
    parser.add_argument("--compare", action="store_true")
    args = parser.parse_args()
    by_profile = {}
    for path in args.mailboxes:
        profile, flags, result, rows = read(path, args.check or args.scored, args.scored)
        by_profile[profile] = rows
        if args.compare:
            compare(profile, rows, args.scored)
        else:
            summary(profile, flags, result, rows)
    if args.check or args.scored:
        for profile, rows in by_profile.items():
            if profile & 1 and profile - 1 in by_profile:
                for a, b in zip(by_profile[profile - 1], reversed(rows), strict=True):
                    for key in ("age", "count", "gap", "arm", "span", "rotation", "words", "gpr"):
                        assert a[key] == b[key], (profile, a["index"], key)


if __name__ == "__main__":
    main()
