#!/usr/bin/env python3
"""Check the original uncached row 13 body at two measured VI opening ages."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_ifetch_uncached import DEVICES, H_VISIBLE, RI_ENABLE, VI_SETUP, elapsed, idle, overlaps

HEADER, ROW = struct.Struct(">63I"), struct.Struct(">22I")
AGES_X2 = (1192, 1333)
VISITS, SEEDS, PHASES = 2, 7, 6
AXES = tuple(product(range(VISITS), (False, True), range(2), range(SEEDS), range(PHASES)))
SIZE = HEADER.size + len(AXES) * ROW.size
WORDS = (0x40084800, *([0] * 10), 0x2484ffff, 0x1480fff5, 0,
         0x40024800, 0, 0x00481023, 0x03e00008, 0)
METRICS = ("inner_count", "outer_count", "outer_cpu_cycles")


def span(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def triple(start, middle, end, steps):
    first, second = elapsed(middle, start), elapsed(end, middle)
    a, b = steps
    if first not in (a // 2, a // 2 + 1) or second not in (b // 2, b // 2 + 1):
        return None
    if first + second != (a + b) // 2:
        return None
    return first - a // 2


def sample(words, axes):
    visit, visible, age, seed, requested = axes
    deadline, target = words[:2]
    opening, closing = words[2:5], words[5:8]
    inner, duration, counter = words[8:11]
    previous, current, post = words[11:14], words[14:17], words[17:20]
    h_start, sequence = words[20:]
    # The eight cycles from the first to the third opening read preserve the half.
    open_half = triple(*opening, (3, 5))
    close_half = triple(*closing, (3, 3))
    outer = elapsed(closing[0], opening[2])
    cycles = None if close_half is None or open_half is None else 2 * outer + close_half - open_half
    age_inner = [2 * elapsed(inner, current[2]) - 1, 2 * elapsed(inner, previous[0]) + 1]
    cycle = None if open_half is None else (2 * opening[2] + open_half) & 0xffffffff
    opening_phase = None if cycle is None else cycle % 6
    launch_age = None if open_half is None else [
        2 * elapsed(opening[2], current[2]) + open_half - 1,
        2 * elapsed(opening[2], previous[0]) + open_half,
    ]
    return dict(visit=visit, visible=visible, target_age_x2=AGES_X2[age], seed=seed,
                request=506 + 70 * age + 10 * seed, requested_phase=requested, deadline=deadline,
                target_launch_cycle=target, launch_cycle=cycle, launch_half=open_half,
                launch_phase=opening_phase, launch_mod3=opening_phase % 3 if opening_phase is not None else None,
                closing_half=close_half, inner_opening_age_x2=age_inner, launch_age_x2=launch_age,
                inner_count=duration, outer_count=outer, outer_cpu_cycles=cycles,
                outer_opening=opening, outer_closing=closing, inner_opening=inner,
                inner_closing=(inner + duration) & 0xffffffff, counter=counter,
                vi_previous=previous, vi_current=current, vi_post=post, h_start=h_start, sequence=sequence)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x55494633, 1, 1):
        raise ValueError("Invalid row 13 phase packet")
    return dict(failed=h[3], complete=h[4], ram=h[5], tv=h[6], target=h[7], origin=h[8], words=h[9],
                ri_before=h[10], ri_after=h[11], guard_errors=h[12], pixel_errors=h[13], vi=h[14:28],
                before=dict(zip(DEVICES, h[28:36], strict=True)),
                after=dict(zip(DEVICES, h[36:44], strict=True)), code=h[44:63],
                rows=[sample(w, axes) for axes, w in zip(AXES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)])


def check(data):
    out = []
    if data["failed"] or data["complete"] != len(AXES):
        out.append(f"Setup {data['failed']:#x}, {data['complete']}/{len(AXES)} completed")
        return out
    if ((data["tv"], data["ram"], data["target"], data["origin"], data["words"])
            != (1, 0x800000, 0xa0764000, 0x38fa80, len(WORDS))
            or data["code"] != WORDS or data["guard_errors"] or data["pixel_errors"]):
        out.append("Changed opcode body, arena, or guards")
    if any((data["vi"][i] & (~0x10000 if i == 0 else 0xffffffff))
           != (v & (~0x10000 if i == 0 else 0xffffffff)) for i, v in VI_SETUP.items()):
        out.append("Changed VI geometry")
    if (not idle(data["before"]) or not idle(data["after"])
            or any(data["before"][k] != data["after"][k] for k in ("dpc", "dpc_current"))
            or not data["ri_before"] & data["ri_after"] & RI_ENABLE):
        out.append("Active device, changed DPC state, or disabled refresh")
    size = len(AXES) // VISITS
    for index, r in enumerate(data["rows"]):
        early, late, post = (r[k] for k in ("vi_previous", "vi_current", "vi_post"))
        times = [elapsed(t, early[0]) for t in (early[2], late[0], late[2], *r["outer_opening"],
                 r["inner_opening"], r["inner_closing"], *r["outer_closing"], post[0], post[2])]
        expected_seq = index + 1 if not r["visit"] else 2 * size - index % size
        if (r["counter"] or not 0 < r["inner_count"] <= r["outer_count"] < 2000
                or r["sequence"] != expected_seq
                or r["h_start"] != (H_VISIBLE if r["visible"] else 0)):
            out.append(f"Row {index}: body return, sample order or aperture")
        if ([b[1] & 0x3fe for b in (early, late, post)] != [112, 114, 114]
                or times != sorted(times) or not 0 < times[2] < 256
                or not r["request"] <= elapsed(r["deadline"], late[2]) <= r["request"] + 2):
            out.append(f"Row {index}: independent VI and Count brackets")
    return out


def focus(rows):
    return [r for r in rows if r["launch_cycle"] == r["target_launch_cycle"] and r["outer_cpu_cycles"] is not None
            and overlaps(r["inner_opening_age_x2"], [r["target_age_x2"]] * 2)]


def phase_groups(rows):
    groups = {}
    for r in focus(rows):
        key = r["visit"], r["visible"], r["target_age_x2"], r["launch_mod3"], r["launch_half"]
        groups.setdefault(key, []).append(r)
    return groups


def paired(left, right):
    pairs = [(a, b) for a, b in product(left, right) if overlaps(a["inner_opening_age_x2"], b["inner_opening_age_x2"])]
    return dict(pairs=len(pairs), signed={k: span(a[k] - b[k] for a, b in pairs) for k in METRICS})


def summarize(data):
    rows = data["rows"]
    groups = phase_groups(rows)
    absolute, halves, visibility = [], [], []
    for visit, visible, age, phase in product(range(VISITS), (False, True), AGES_X2, range(3)):
        label = dict(visit=visit, visible=visible, age_x2=age, phase=phase)
        for half in (0, 1):
            r = groups.get((visit, visible, age, phase, half), [])
            absolute.append(dict(**label, half=half, samples=len(r), **{k: span(s[k] for s in r) for k in METRICS}))
        halves.append(dict(**label, **paired(groups.get((visit, visible, age, phase, 1), []),
                                            groups.get((visit, visible, age, phase, 0), []))))
    for visit, age, phase, half in product(range(VISITS), AGES_X2, range(3), (0, 1)):
        visibility.append(dict(visit=visit, age_x2=age, phase=phase, half=half,
                               **paired(groups.get((visit, True, age, phase, half), []),
                                        groups.get((visit, False, age, phase, half), []))))
    age_deltas = []
    for visit, visible, phase, half in product(range(VISITS), (False, True), range(3), (0, 1)):
        early, late = (groups.get((visit, visible, age, phase, half), []) for age in AGES_X2)
        age_deltas.append(dict(visit=visit, visible=visible, phase=phase, half=half,
                               signed={k: span(a[k] - b[k] for a, b in product(late, early)) for k in METRICS}))
    return dict(functional_issues=check(data),
                phase_mismatches=sum(r["target_launch_cycle"] != r["launch_cycle"] for r in rows),
                focus_samples=len(focus(rows)), absolute=absolute, half1_minus_half0=halves,
                visible_minus_closed=visibility, late_minus_early=age_deltas)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check-phase", action="store_true", help="require both ages and all phase pairs")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        result = summarize(data)
        errors = result["functional_issues"]
        if args.check_phase and not errors and (
                result["phase_mismatches"] or any(not r["pairs"] for k in
                ("half1_minus_half0", "visible_minus_closed") for r in result[k])):
            errors.append("Phase mismatch or missing matched aperture")
        if args.json:
            args.json.write_text(json.dumps(result if args.summary else dict(data, **result), indent=2) + "\n")
        print(f"{data['complete']}/{len(AXES)} trials, {result['focus_samples']} focus samples, "
              f"{result['phase_mismatches']} phase mismatches")
        for problem in errors:
            print(problem)
        return bool(errors)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
