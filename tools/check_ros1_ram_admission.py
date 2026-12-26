#!/usr/bin/env python3
"""Decode RRA1 and fit ROS1 bit-and-time inequalities to one continuous clock."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ri_collision import BANK, difference
from check_ri_collision_demand import VISIT
from ros_slot_fit import ISSUE, compatible_slots
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s39I")
ROW = Struct(VISIT.format + "7I")
ARMS = ("marker", "allocate-sw", "cold-lw", "hot-lw", "uncached-lw",
        "cross-sw", "cross-lw", "cross-uncached")
RAM_NEAR = (*range(-48, 25, 2), *range(34, 105, 2))
RAM_WIDE = (-48, -36, -26, -18, -12, 12, 25, 39, 54, 64, 92, 103, 116)
CROSS = (-36, -18, -6, 6, 18, 42, 54, 66, 78, 94)
EARLY, LATE = -420, 220
MARKERS = 147
PERIOD_LABEL = 1972
PHASE_CORRECTION = (0, -1, 1)  # half CPU clocks
PORTS = (0xa4700010, 0x801b2a00, 0x801b2a00, 0x801b2a00,
         0xa01b2a00, 0x801b2a00, 0x801b2a00, 0xa01b2a00)


def ram_schedule(version, bank):
    if version == 1:
        yield from ((age, (step + 3 * bank) % 6) for step, age in enumerate(RAM_NEAR))
        return
    yield from ((age, (step + 3 * bank) % 6) for step, age in enumerate(RAM_WIDE))
    for start in (-11 - 4 * bank, 69):
        yield from ((age, phase) for age in range(start, start + 10, 2) for phase in range(6))


def schedule(version):
    for bank in range(2):
        memory = [(arm, age, phase) for age in (EARLY, LATE)
                  for phase in range(6) for arm in range(1, 8)]
        memory += [(arm, age, phase) for age, phase in ram_schedule(version, bank)
                   for arm in range(1, 5)]
        memory += [(arm, age, (step + 3 * bank) % 6) for step, age in enumerate(CROSS)
                   for arm in range(5, 8)]
        group = len(memory) + MARKERS
        for i in range(group):
            n = i * MARKERS // group
            if (i + 1) * MARKERS // group != n:
                step, residue = divmod(n, 3)
                age = -480 if step == 0 else LATE if step == 1 else 13 * (step - 2) % 47 - 34
                yield bank, 0, age, residue + 3 * (step & 1), n
            else:
                yield bank, *memory[i - n], None


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "RRA1"):
            raise ValueError("Expected a completed #2497 RAM admission mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RRA1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, elapsed, origin, code, slot, ri, final_ri = h[:12]
    plan = list(schedule(version))
    if profile == 17:
        plan.reverse()
    if (magic != b"RRA1" or version not in (1, 2) or profile not in (16, 17) or expected != len(plan)
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RRA1 layout or selection")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        bank, arm, age, phase, marker = plan[i]
        if (w[53], w[44], w[45], w[42], w[41], w[52]) != (arm, bank * BANK, age, phase, origin, PERIOD_LABEL):
            raise ValueError(f"Incorrect RRA1 schedule at row {i}")
        if (w[43], w[47]) != (PORTS[arm], 0xa01b3300 if arm >= 5 else 0xa01b2b00):
            raise ValueError(f"Incorrect RRA1 address at row {i}")
        op, close, sync = w[27:30], w[30:33], w[54:57]
        opening_half = difference(op[1], op[0]) - 1
        close_half = difference(close[1], close[0]) - 1
        sync_half = difference(sync[1], sync[0]) - 1
        observed = (2 * ((op[0] - origin) & 0xffffffff) + opening_half + ISSUE) % 6
        clocks = 2 * difference(close[0], op[2]) + close_half - opening_half
        drain = 2 * difference(sync[0], close[2]) + sync_half - close_half
        flags_row, stage = w[51], w[40]
        valid = (opening_half in (0, 1) and close_half in (0, 1) and sync_half in (0, 1)
                 and observed == phase and clocks == w[50]
                 and difference(op[2], op[0]) == 4 and difference(close[2], close[0]) == 3
                 and difference(sync[2], sync[0]) == 3)
        rows.append(dict(index=i, bank=bank, arm=ARMS[arm], marker=marker,
                         offset=age, phase=observed, planned_phase=phase, phase_ok=valid,
                         clocks=clocks, drain=drain, stage=stage, flags=flags_row,
                         opening=op, closing=close, sync=sync, half=opening_half,
                         port=w[43], prime_port=w[47], prime=w[33:36], prior=w[57], after=w[58],
                         value=w[36], tags=w[37:39], forecast=w[39],
                         pre=[w[j:j + 3] for j in range(0, 12, 3)],
                         post=[w[j:j + 3] for j in range(12, 21, 3)],
                         confirm=[w[j:j + 3] for j in range(21, 27, 3)]))
    return dict(version=version, profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed,
                origin=origin, code=code, slot=slot, ri=(ri, final_ri), boot=h[12:16],
                saved=h[16:24], video=h[24:32], restored=h[32:40], mailbox=mailbox, rows=rows)


def timeline(rows):
    """Use nominal Count only to label observed transition gaps."""
    origin = rows[0]["pre"][0][0]
    previous = None
    ordinal = 0
    anchors = []
    for row in rows:
        for name in ("pre", "post"):
            for j, (lo, bank, hi) in enumerate(row[name]):
                left, right = difference(lo, origin), difference(hi, origin)
                middle = left + right
                if previous is not None:
                    delta = middle - previous
                    steps = (delta + PERIOD_LABEL) // (2 * PERIOD_LABEL)
                    if steps < 1 or abs(delta - steps * 2 * PERIOD_LABEL) > 448:
                        raise ValueError(f"Ambiguous ordinal at row {row['index']} {name} {j}")
                    ordinal += steps
                else:
                    steps = 0
                previous = middle
                anchors.append(dict(row=row["index"], position=name, slot=j, line=ordinal, steps=steps,
                                    bank=int(bool(bank & BANK)), lo=4 * left, hi=4 * (right + 1),
                                    withheld=name == "post" and j == 2))
                if name == "pre" and j == 3:
                    row["line"] = ordinal + 1
        row["issue"] = 4 * difference(row["opening"][0], origin) + 2 * (row["half"] + ISSUE)
        row["corrected_issue"] = row["issue"] - PHASE_CORRECTION[row["phase"] % 3]
        old = bool(row["pre"][-1][1] & BANK)
        row["skipped_toggle"] = bool(row["confirm"][0][1] & BANK) == old
        if row["marker"] is not None:
            row["new"] = bool(row["value"] & BANK) != old
    return origin, anchors


def upper_envelope(points):
    """Build the convex maximum of affine functions, sorted by slope."""
    distinct = {}
    for slope, intercept in points:
        distinct[slope] = max(distinct.get(slope, intercept), intercept)
    hull = []
    for slope, intercept in sorted(distinct.items()):
        start = None
        while hull:
            earlier_slope, earlier_intercept, earlier_start = hull[-1]
            start = Fraction(earlier_intercept - intercept, slope - earlier_slope)
            if earlier_start is None or start > earlier_start:
                break
            hull.pop()
        hull.append((slope, intercept, start if hull else None))
    return hull


def vertices(hull, rates):
    lo, hi = rates
    rates = [lo, *(x for _, _, x in hull if x is not None and lo < x < hi), hi]
    out = []
    index = 0
    for rate in rates:
        while index + 1 < len(hull) and hull[index + 1][2] <= rate:
            index += 1
        m, b, _ = hull[index]
        out.append((rate, m * rate + b))
    return out


class Clock:
    """An affine epoch and rate bounded by strict-lower, inclusive-upper intervals."""

    def __init__(self, limits):
        lower = [(n, a) for n, a, _ in limits if a is not None]
        upper = [(n, b) for n, _, b in limits if b is not None]
        lo, hi = None, None
        for n, a in lower:
            for m, b in upper:
                span = n - m
                if not span:
                    if a >= b:
                        raise ValueError("Incompatible same-line clock bounds")
                    continue
                if span > 0 and (lo is None or (a - b) * lo.denominator > span * lo.numerator):
                    lo = Fraction(a - b, span)
                elif span < 0 and (hi is None or (a - b) * hi.denominator > span * hi.numerator):
                    hi = Fraction(a - b, span)
        if lo is None or hi is None or lo >= hi:
            raise ValueError("No bounded common clock fits the constraints")
        self.rates = lo, hi
        self.lower = vertices(upper_envelope([(-n, a) for n, a in lower]), self.rates)
        self.upper = [(t, -x) for t, x in vertices(upper_envelope([(n, -b) for n, b in upper]), self.rates)]

    def at(self, line):
        return (min(x + line * t for t, x in self.lower), max(x + line * t for t, x in self.upper))

    def age(self, issue, line):
        lo, hi = self.at(line)
        return issue - hi, issue - lo

    def report(self):
        return dict(period_cpu=[float(x / 2) for x in self.rates],
                    rate_half_cpu=[(x.numerator, x.denominator) for x in self.rates],
                    epoch_vertices=[[(str(t), str(x)) for t, x in side] for side in (self.lower, self.upper)])


def marker_interval(row):
    residue = row["phase"] % 3
    extra = row["clocks"] - (25 + (residue == 1))
    slots = compatible_slots(residue, extra, row["new"])
    return slots[0] if slots else None


def clock_bound(row, age):
    lo, hi = age
    issue = row["corrected_issue"]
    return (row["line"], issue - hi if hi is not None else None, issue - lo if lo is not None else None)


def validation(age, target):
    lo, hi = age
    a, b = target
    if (a is not None and hi <= a) or (b is not None and lo >= b):
        return "contradiction"
    if (a is None or a <= lo) and (b is None or hi <= b):
        return "contained"
    return "ambiguous"


def compare_issues(early, late, rates):
    delta = late["issue"] - early["issue"]
    lines = late["line"] - early["line"]
    return min(delta - lines * t for t in rates)


def summarize_ram(rows, clock):
    quiet = defaultdict(set)
    cases = defaultdict(list)
    for row in rows:
        if row["marker"] is not None:
            continue
        if row["offset"] in (EARLY, LATE):
            quiet[row["arm"], row["phase"]].add(row["clocks"])
        cases[row["arm"], row["bank"], row["phase"] % 3].append(row)
    result = []
    for (arm, bank, residue), visits in sorted(cases.items()):
        zero, delayed, active = [], [], []
        for row in visits:
            baseline = quiet[arm, row["phase"]]
            if len(baseline) != 1:
                continue
            row["quiet"] = next(iter(baseline))
            row["excess"] = row["clocks"] - row["quiet"]
            age = clock.age(row["issue"], row["line"])
            row["cutoff_age"] = [float(x / 2) for x in age]
            active.append(row)
            if row["excess"] == 0:
                zero.append((row, age))
            elif row["excess"] > 0:
                delayed.append((row, age))
        out = dict(arm=arm, bank=bank, residue=residue, visits=len(active), quiet=len(zero),
                   delayed=len(delayed), lower_than_quiet=len(active) - len(zero) - len(delayed))
        result.append(out)
        if not delayed:
            continue
        earliest = [item for item in zero
                    if all(compare_issues(item[0], d, clock.rates) > 0 for d, _ in delayed)]
        latest = [item for item in zero
                  if all(compare_issues(d, item[0], clock.rates) > 0 for d, _ in delayed)]
        onset_hi = min(delayed, key=lambda x: x[1][1])
        release_lo = max(delayed, key=lambda x: x[1][0])
        out["boundary_quiet"] = len(zero) - len(earliest) - len(latest)
        if earliest:
            onset_lo = max(earliest, key=lambda x: x[1][0])
            out["onset"] = [float(onset_lo[1][0] / 2), float(onset_hi[1][1] / 2)]
            out["onset_witnesses"] = [onset_lo[0]["index"], onset_hi[0]["index"]]
        if latest:
            release_hi = min(latest, key=lambda x: x[1][1])
            out["release"] = [float(release_lo[1][0] / 2), float(release_hi[1][1] / 2)]
            out["release_witnesses"] = [release_lo[0]["index"], release_hi[0]["index"]]
    return result


def analyze(packet):
    valid = [r for r in packet["rows"] if r["stage"] and r["phase_ok"] and not r["flags"]]
    if not valid:
        return
    origin, anchors = timeline(valid)
    packet.update(clock_origin=origin, anchors=anchors)
    raw_train = [(a["line"], a["lo"], a["hi"]) for a in anchors if not a["withheld"]]
    raw_holdout = [a for a in anchors if a["withheld"]]
    try:
        raw = Clock(raw_train)
        packet["raw_clock"] = raw.report()
        packet["raw_clock"].update(withheld=len(raw_holdout),
            incompatible=[a["row"] for a in raw_holdout
                          if raw.at(a["line"])[0] >= a["hi"] or raw.at(a["line"])[1] <= a["lo"]])
    except ValueError as error:
        raw = None
        packet["raw_clock"] = dict(error=str(error))

    marks = [r for r in valid if r["marker"] is not None]
    trains, holdout = [], []
    invalid = []
    for mark in marks:
        if mark["skipped_toggle"]:
            continue
        age = marker_interval(mark)
        if age is None:
            invalid.append(mark["index"])
            continue
        mark["observed_class"] = [x / 2 if x is not None else None for x in age]
        (holdout if mark["marker"] % 5 == 4 else trains).append((mark, age))
    report = dict(training=len(trains), withheld=len(holdout), classified={},
                  skipped=sum(r["skipped_toggle"] for r in marks), unsupported=invalid, verified=False)
    packet["marker_clock"] = report
    try:
        fit = Clock([clock_bound(row, age) for row, age in trains])
        report["training_fit"] = fit.report()
        counts = Counter()
        for row, age in holdout:
            projected = fit.age(row["corrected_issue"], row["line"])
            row["training_cutoff_age"] = [float(x / 2) for x in projected]
            row["withheld_verdict"] = validation(projected, age)
            counts[row["withheld_verdict"]] += 1
        report["classified"] = dict(counts)
        full = Clock([clock_bound(row, age) for row, age in trains + holdout])
        report["full_fit"] = full.report()
        if raw:
            report["rate_overlaps_raw"] = max(raw.rates[0], full.rates[0]) <= min(raw.rates[1], full.rates[1])
        report["verified"] = (bool(counts["contained"]) and not invalid and not counts["contradiction"]
                              and report.get("rate_overlaps_raw", False))
        missed = Counter()
        for row in marks:
            if not row["skipped_toggle"]:
                continue
            projected = full.age(row["corrected_issue"], row["line"])
            row["cutoff_age"] = [float(x / 2) for x in projected]
            observed = marker_interval(row)
            if observed is not None:
                row["skipped_projection"] = validation(projected, observed)
                missed[row["skipped_projection"]] += 1
        report["skipped_projections"] = dict(missed)
        if report["verified"]:
            packet["memory_boundaries"] = summarize_ram(valid, full)
    except ValueError as error:
        report["error"] = str(error)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--check", action="store_true", help="check the guest verdict and held-out projections")
    args = parser.parse_args()
    try:
        packet = decode(args.input.read_bytes())
        try:
            analyze(packet)
        except ValueError as error:
            packet["clock_error"] = str(error)
        print(json.dumps(packet, indent=2))
        if args.check and (packet["flags"] or packet["count"] != packet["expected"]
                           or any(not r["phase_ok"] or not r["stage"] or r["flags"] for r in packet["rows"])
                           or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError("RRA1 scope failed")
        if args.check and (not packet.get("marker_clock", {}).get("verified")
                           or packet.get("raw_clock", {}).get("incompatible")):
            raise ValueError("RRA1 clock or held-out projection failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
