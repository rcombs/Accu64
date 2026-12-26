#!/usr/bin/env python3
"""Fold the ADR1 continuous VI epoch and compare matched refill prefixes."""

from argparse import ArgumentParser
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import combinations
import csv
import json
from pathlib import Path

from check_adjacent_replacement import decode, elapsed
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

# The nominal rate identifies discrete labels in short, observed gaps.
# Every projection uses the measured brackets and a free clock slope.
NOMINAL_HALF_LINE = Fraction(2979 * 16 + 3, 16)
BANK = 0x10000


def label_rows(rows):
    field = 0
    previous = None
    field_lengths = []
    for row in rows:
        compare = row["compare"]
        if previous is not None:
            gap = 2 * elapsed(previous["edge"][1], row["edge"][1])
            slots = round(gap / NOMINAL_HALF_LINE)
            step = compare - previous["compare"]
            if not 0 < slots < 100 or abs(gap - slots * NOMINAL_HALF_LINE) > 128:
                raise ValueError("Compare Count and line gap do not identify a unique nearby half-line")
            if slots != step:
                # A valid field repeats the final half-line. Infer its
                # extent from Count and the two actual register labels.
                field_length = slots - step
                if not 520 <= field_length <= 530 or step >= 0:
                    raise ValueError("Compare gap does not correspond to the reported lines")
                field_lengths.append(field_length)
                field += field_length
        row["line"] = field + compare
        previous = row
    if not field_lengths or len(set(field_lengths)) != 1:
        raise ValueError("Visits do not witness one continuous field geometry")
    return field_lengths[0]


def intersect_by_line(samples):
    merged = {}
    for line, lo, hi in samples:
        previous = merged.get(line, (lo, hi))
        merged[line] = max(previous[0], lo), min(previous[1], hi)
    if any(lo > hi for lo, hi in merged.values()):
        raise ValueError("Clock witnesses on the same line disagree")
    return [(n, *interval) for n, interval in sorted(merged.items())]


def rate_bounds(observations, lower, upper):
    """Find the complete affine-clock rate interval using exact cross products."""
    low_a, low_b = lower.numerator, lower.denominator
    high_a, high_b = upper.numerator, upper.denominator
    for (m, a, b), (n, c, d) in combinations(observations, 2):
        span = n - m
        if (c - b) * low_b > low_a * span:
            low_a, low_b = c - b, span
        if (d - a) * high_b < high_a * span:
            high_a, high_b = d - a, span
    if low_a * high_b > high_a * low_b:
        raise ValueError("No shared clock rate satisfies the sampled brackets")
    return Fraction(low_a, low_b), Fraction(high_a, high_b)


def projection(samples, rate, line):
    """Conservative projection preserving outward clock-rate uncertainty."""
    lower, upper = rate
    # Denominators are fixed for the full loop. Avoid converting every
    # candidate projection through Fraction.
    d = lower.denominator * upper.denominator
    a = lower.numerator * upper.denominator
    b = upper.numerator * lower.denominator
    lo, hi = None, None
    for n, first, last in samples:
        delta = line - n
        x = first * d + delta * (a if delta >= 0 else b)
        y = last * d + delta * (b if delta >= 0 else a)
        lo = x if lo is None else max(lo, x)
        hi = y if hi is None else min(hi, y)
    return Fraction(lo, d), Fraction(hi, d)


def analyze(packet):
    rows = packet["rows"]
    if len(rows) != packet["expected"]:
        raise ValueError("The continuous clock fit needs the complete epoch")
    field_length = label_rows(rows)
    origin = rows[0]["edge"][0]

    def clock(stamp):
        # The first observation can be preceded by one partial line.
        return 2 * (elapsed(origin - 0x80000000, stamp) - 0x80000000)

    vi, bank, refinements = (defaultdict(list) for _ in range(3))
    for index, row in enumerate(rows):
        line = row["line"]
        row["index"] = index
        row["open_cpu"] = clock(row["stamp"][2]) + row["phase"] % 2
        held = row["holdout"]
        vi[held].append((line, clock(row["edge"][0]), clock(row["edge"][1]) + 1))
        for lo, hi, _, beam in row["bank"]:
            steps = round(elapsed(row["edge"][1], hi) / NOMINAL_HALF_LINE)
            witness = line + 2 * steps
            if (beam & 0x3fe) != witness % field_length:
                raise ValueError(f"BANK witness line/count disagreement at visit {index}")
            bank[held].append((witness, clock(lo), clock(hi) + 1))
        if row["marker"]:
            before, after = row["marker_pre"][1], row["poll_ri"]
            toggle = bool((before ^ after) & BANK)
            row["marker_toggle"] = toggle
            row["marker_new"] = bool((row["value"] ^ before) & BANK) if toggle else None
            row["marker_issue_cpu"] = row["open_cpu"] + 2
            # The load starts two slots after the third Count read. Its
            # transaction's sample is enclosed by issue and the first
            # closing Count read. The no-toggle visits provide no edge.
            if toggle:
                issue, close = row["marker_issue_cpu"], row["open_cpu"] + row["clocks"]
                bounds = (-2**31, close) if row["marker_new"] else (issue, 2**31)
                refinements[held].append((line + 2, *bounds))

    nominal_range = (NOMINAL_HALF_LINE * Fraction(1999, 2000),
                     NOMINAL_HALF_LINE * Fraction(2001, 2000))
    training = [intersect_by_line(sample[False]) for sample in (vi, bank)]
    train_rate = rate_bounds(training[0], *nominal_range)
    train_rate = rate_bounds(training[1], *train_rate)
    combined = [intersect_by_line(sample[False] + sample[True]) for sample in (vi, bank)]
    rate = rate_bounds(combined[0], *train_rate)
    rate = rate_bounds(combined[1], *rate)
    refined_training = intersect_by_line(bank[False] + refinements[False])
    refined_train_rate = rate_bounds(refined_training, *train_rate)
    refined = intersect_by_line(bank[False] + bank[True] + refinements[False] + refinements[True])
    refined_rate = rate_bounds(refined, max(rate[0], refined_train_rate[0]), min(rate[1], refined_train_rate[1]))

    def relative_bounds(at, bracket):
        return [float(at - bracket[1]), float(at - bracket[0])]

    classes = defaultdict(Counter)
    for row in rows:
        line = row["line"]
        opening = row["open_cpu"]
        row["compare_age_cpu"] = relative_bounds(opening, projection(combined[0], rate, line))
        row["next_bank_coarse_cpu"] = relative_bounds(opening, projection(combined[1], rate, line + 2))
        row["next_bank_age_cpu"] = relative_bounds(opening, projection(refined, refined_rate, line + 2))
        if row["marker"]:
            row["marker_issue_age_cpu"] = [age + 2 for age in row["next_bank_age_cpu"]]
            classes["marker", row["marker_new"]][row["clocks"]] += 1
            continue
        cadence = 141 if row["state"] else 75
        quiet = (78 + (row["length"] - 1) * cadence + row["phase"] % 3) // 2
        row["quiet_cpu"] = quiet
        row["excess_cpu"] = row["clocks"] - quiet
        row["excess_through_sync_cpu"] = row["through_sync"] - quiet - 8
        arm = "holdout" if row["holdout"] else "quiet" if row["delay"] < 0 else row["length"]
        classes[arm, row["state"]][row["excess_cpu"]] += 1
    pairs, clean = matched_contrasts(rows)
    return dict(field_half_lines=field_length, period_cpu=[float(2 * x) for x in rate],
                training_period_cpu=[float(2 * x) for x in train_rate],
                refined_period_cpu=[float(2 * x) for x in refined_rate],
                training_brackets=[len(x[False]) for x in (vi, bank, refinements)],
                holdout_brackets=[len(x[True]) for x in (vi, bank, refinements)],
                classes=[dict(arm=arm, state=state, clocks=dict(values))
                         for (arm, state), values in classes.items()],
                grade_counts=dict(Counter(row["grade"] for row in rows)),
                prefix_pairs=pairs, clean_pairs=clean)


def matched_contrasts(rows):
    dirty, clean = defaultdict(list), defaultdict(list)
    for row in rows:
        if (row["holdout"] or row["marker"] or row["delay"] < 0
                or row["flags"] or not row["phase_ok"]):
            continue
        groups = dirty if row["state"] else clean
        groups[row["length"], row["phase"]].append(row)

    def matched(a, b, length, phase):
        # Compare visits only where the independent opening apertures
        # intersect and the DPC-phase and Count half match.
        left, right = a["compare_age_cpu"], b["compare_age_cpu"]
        lo, hi = max(left[0], right[0]), min(left[1], right[1])
        if lo <= hi:
            return dict(before=a["index"], after=b["index"], length=length, phase=phase,
                        compare_age_cpu=[lo, hi], delta_cpu=b["clocks"] - a["clocks"],
                        excess_delta_cpu=b["excess_cpu"] - a["excess_cpu"])
        return None

    prefix_pairs, clean_pairs = [], []
    for (length, phase), later in dirty.items():
        for b in later:
            for a in dirty.get((length - 1, phase), ()):
                if match := matched(a, b, length, phase):
                    prefix_pairs.append(match)
            for a in clean.get((length, phase), ()):
                if match := matched(a, b, length, phase):
                    clean_pairs.append(match)
    return prefix_pairs, clean_pairs


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--table", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        mailbox = None
        if raw.startswith(b"ASMB"):
            mailbox, raw = decode_mailbox(raw)
        packet = decode(raw)
        if not packet["epoch"] or mailbox and (
            mailbox["id"] != 1589 or mailbox["status"] or mailbox["parameter"] not in (5, 6)
        ):
            raise ValueError("Expected a continuous ADR1 sweep")
        packet["summary"] = analyze(packet)
        packet["mailbox"] = mailbox
        rows = packet["rows"]
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.table:
            with args.table.open("w", newline="") as file:
                fields = ("index", "line", "compare", "phase", "delay", "length", "state", "holdout",
                          "release", "open_cpu", "clocks", "excess_cpu", "excess_through_sync_cpu", "grade",
                          "guest_age_cpu",
                          "compare_age_cpu", "next_bank_age_cpu", "marker_new", "marker_issue_age_cpu")
                writer = csv.DictWriter(file, fields, delimiter="\t", extrasaction="ignore")
                writer.writeheader()
                writer.writerows(rows)
        summary = packet["summary"]
        print(f"ADR1 continuous: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        print(f"{summary['field_half_lines']} observed half-lines per field; "
              f"measured rate {summary['refined_period_cpu']} CPU clocks per line")
        print(f"{len(summary['prefix_pairs'])} phase-matched adjacent prefix pairs")
        if args.check and (packet["complete"] != packet["expected"] or packet["flags"]
                           or any(not r["phase_ok"] or r["flags"] for r in rows)
                           or mailbox and not passing_result(mailbox["result"])):
            raise ValueError("ADR1 continuous scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
