#!/usr/bin/env python3
"""Compare ADR1 refill schedules with independently witnessed RI opportunities."""

from argparse import ArgumentParser
from collections import Counter, defaultdict
from fractions import Fraction
import json
from math import ceil, floor
from pathlib import Path

from check_adjacent_replacement import decode, elapsed
from check_adr1_epoch import BANK, NOMINAL_HALF_LINE, intersect_by_line, label_rows, projection, rate_bounds
from check_pi_read_admission import passing_result
from ros_slot_fit import compatible_slots
from scope_mailbox import decode as decode_mailbox

# Work in half CPU clocks. Count increments every four units and one
# RCP slot is three units. The nominal line length only labels a gap.
PERIOD = 4 * NOMINAL_HALF_LINE
PERIOD_RANGE = (PERIOD - 1, PERIOD + 1)
PHASE_CORRECTION = (0, 1, -1)
FULL_MASK = 0xff00
REFRESH_GROUPS = (0xaa00, 0x5500)
HOLDS = (54, 56)
UNBOUNDED = 2**48


def absolute(count, origin):
    return 4 * (elapsed(origin - 0x80000000, count) - 0x80000000)


def opening(row, origin):
    return absolute(row["stamp"][2], origin) + 2 * (row["phase"] & 1)


def interval(counts, origin):
    return absolute(counts[0], origin), absolute(counts[1], origin) + 2


def opportunity_samples(row, origin):
    compare = interval(row["edge"], origin)
    samples = []
    for lo, hi, ri, beam in row["bank"]:
        start, end = interval((lo, hi), origin)
        steps = round(Fraction(end - compare[1], PERIOD))
        if not 0 < steps < 8 or abs(end - compare[1] - steps * PERIOD) > 256:
            raise ValueError(f'BANK witness has no unique line label at visit {row["index"]}')
        samples.append((steps, start, end, bool(ri & BANK), beam))
    return samples


def marker_bounds(row, origin, use_service):
    before = bool(row["marker_pre"][1] & BANK)
    after = bool(row["poll_ri"] & BANK)
    value = bool(row["value"] & BANK)
    issue = opening(row, origin) + 4
    if use_service:
        residue = row["issue_phase"] % 3
        excess = row["clocks"] - (27 + (residue == 1))
        possible = compatible_slots(residue, excess, value != before)
        # The timed RI load can suppress the toggle. Keep the physical
        # pre/shot/post relationship as an independent condition.
        if len(possible) != 1 or (before == after) != (value == before and excess == 3):
            raise ValueError(f'RI marker service or BANK disagrees at visit {row["index"]}')
        lo, hi = possible[0]
        corrected_issue = issue + PHASE_CORRECTION[residue]
        return (corrected_issue - hi if hi is not None else -UNBOUNDED,
                corrected_issue - lo if lo is not None else UNBOUNDED)
    if before == after:
        return None
    return (-UNBOUNDED, opening(row, origin) + 2 * row["clocks"]) if value != before else (issue, UNBOUNDED)


def merge_interval(a, b):
    return max(a[0], b[0]), min(a[1], b[1])


def check_marker_holdouts(windows, held):
    outcomes = Counter()
    for row, proposed in held:
        window = windows[row]
        intersection = merge_interval(window, proposed)
        state = ("disjoint" if intersection[0] > intersection[1] else
                 "contained" if intersection == window else "compatible")
        outcomes[state] += 1
    return dict(outcomes)


def continuous_windows(rows, origin, mode):
    field_length = label_rows(rows)
    samples, compare, marks = [], [], []
    held = []
    for row in rows:
        line = row["line"]
        compare.append((line, *interval(row["edge"], origin)))
        for steps, lo, hi, _, beam in opportunity_samples(row, origin):
            label = line + 2 * steps
            if beam & 0x3fe != label % field_length:
                raise ValueError(f'BANK beam and Count disagree at visit {row["index"]}')
            if not row["holdout"]:
                samples.append((label, lo, hi))
        if row["marker"] and mode != "bank":
            bounds = marker_bounds(row, origin, use_service=mode == "service")
            if bounds is not None:
                if row["holdout"]:
                    held.append((row["index"], bounds))
                else:
                    marks.append((line + 2, *bounds))

    # Match the global VI ordinal and fit the clock from independent
    # Count brackets. For service-fit trials the RI sample, rather than
    # the public polling latency, defines the cutoff.
    nominal = tuple(value / 2 for value in PERIOD_RANGE)
    rate = rate_bounds(intersect_by_line(compare), *nominal)
    source = marks if mode == "service" else samples + marks
    source = intersect_by_line(source)
    rate = rate_bounds(source, *rate)
    windows = {row["index"]: projection(source, rate, row["line"] + 2) for row in rows}
    holdouts = check_marker_holdouts(windows, held)
    if holdouts.get("disjoint"):
        raise ValueError(f'{holdouts["disjoint"]} held-out markers disagree')
    return windows, dict(method=mode, training=len(source), holdouts=holdouts,
                         period_cpu=[float(x) for x in rate])


def stopped_windows(rows, origin):
    # VI_CURRENT is zero after stopping. The next opportunity is one
    # horizontal period after this visit's actual compare. Preserve local
    # alignment across restarts instead of joining different beam epochs.
    observations = {row["index"]: [(step, lo, hi) for step, lo, hi, _, _ in opportunity_samples(row, origin)]
                    for row in rows}
    rates = PERIOD_RANGE
    for sample in observations.values():
        rates = rate_bounds(sample, *rates)
    windows = {index: projection(sample, rates, 1) for index, sample in observations.items()}
    if any(lo > hi for lo, hi in windows.values()):
        raise ValueError("A stopped visit's BANK brackets disagree")
    compare = {row["index"]: interval(row["edge"], origin) for row in rows}
    period = [float(rate / 2) for rate in rates]
    attempts = {}
    for service in (True, False):
        method = "local service" if service else "local marker bit"
        try:
            training = (-UNBOUNDED, UNBOUNDED)
            holdout = []
            for row in (r for r in rows if r["marker"]):
                bounds = marker_bounds(row, origin, service)
                if bounds is None:
                    continue
                index = row["index"]
                lo, hi = compare[index]
                if row["holdout"]:
                    holdout.append((index, bounds))
                else:
                    training = merge_interval(training, (bounds[0] - hi, bounds[1] - lo))
            if training[0] > training[1]:
                raise ValueError("no shared compare-to-refresh offset")
            projected = {i: merge_interval(window, (compare[i][0] + training[0], compare[i][1] + training[1]))
                         for i, window in windows.items()}
            if any(lo > hi for lo, hi in projected.values()):
                raise ValueError("marker projection disagrees with the local BANK brackets")
            holdouts = check_marker_holdouts(projected, holdout)
            if holdouts.get("disjoint"):
                raise ValueError(f'{holdouts["disjoint"]} independent held-out markers disagree')
        except ValueError as error:
            attempts[method] = str(error)
            continue
        return projected, dict(method=method, holdouts=holdouts, period_cpu=period,
                               compare_to_bank_half_clocks=training,
                               incompatible_fits=attempts)
    return windows, dict(method="post-BANK per stopped visit", holdouts={}, period_cpu=period,
                         incompatible_fits=attempts)


def clock_windows(rows, origin, stopped):
    if stopped:
        return stopped_windows(rows, origin)
    attempts = {}
    for mode in ("service", "marker-bit", "bank"):
        try:
            windows, report = continuous_windows(rows, origin, mode)
        except ValueError as error:
            attempts[mode] = str(error)
        else:
            report["incompatible_fits"] = attempts
            return windows, report
    raise ValueError(f'No independent active refresh epoch: {attempts}')


def bank_candidates(row, origin):
    # The RAM visit can obscure the target transition. Keep both
    # polarities admissible when we have no same-opportunity witness.
    one = [bank for step, _, _, bank, _ in opportunity_samples(row, origin) if step == 1]
    return tuple(map(int, one)) if one else (0, 1)


def first_and_last_slots(edge, issue):
    # The caller has already aligned the LW issue to the RCP lattice.
    # The closed marker bracket admits the slot on or after each edge.
    return tuple(ceil(Fraction(point - issue, 3)) for point in edge)


def edge_tie_slots(edge, issue, first):
    """Retain slots where the closed bracket allows exact coincidence."""
    last_tie = floor(Fraction(edge[1] - issue, 3))
    return list(range(first, last_tie + 1))


def schedules(length, slot, hold):
    """Consider both arbitration orders at an exact admission tie.

    The 47-slot recurrence, completion of the prior read at +12,
    writeback +27..+37 and next demand +40 come from DSR1/RWR1.
    Each later demand inherits any delay from this single opportunity.
    """
    answers = []
    if slot <= 0:
        answers.append(("first-demand", 0, slot, max(0, hold + slot)))
        if slot < 0:
            return answers
    previous = 0
    for _ in range(1, length):
        age = slot - previous
        if age <= 27:
            answers.append(("prior-read", previous, age, hold + max(age, 12) - 27))
            if age < 27:
                return answers
        if age <= 40:
            answers.append(("prior-write", previous, age, hold + max(age, 37) - 40))
            if age < 40:
                return answers
        previous += 47
    answers.append(("after-final-demand", previous, slot - previous, 0))
    return answers


def model(row, edge, origin):
    issue = opening(row, origin) + 4 + PHASE_CORRECTION[row["issue_phase"] % 3]
    first, last = first_and_last_slots(edge, issue)
    quiet_half = 78 + (row["length"] - 1) * (141 if row["state"] else 75) + row["phase"] % 3
    quiet = quiet_half // 2
    path_points = defaultdict(set)
    clocks_by_hold = {hold: set() for hold in HOLDS}
    for slot in range(first, last + 1):
        for hold in HOLDS:
            for stage, prior, age, delay in schedules(row["length"], slot, hold):
                clocks = (quiet_half + 3 * delay) // 2
                path_points[stage].add((slot, prior, age, hold, clocks))
                clocks_by_hold[hold].add(clocks)
    predicted = sorted(set().union(*clocks_by_hold.values()))
    verdict = ("contradiction" if row["clocks"] not in predicted else
               "unique" if len(predicted) == 1 else "compatible")
    return dict(issue_half_clocks=issue, edge_half_clocks=list(map(str, edge)), slots=[first, last],
                edge_tie_slots=edge_tie_slots(edge, issue, first),
                possible_new_bank=sorted(set(bank_candidates(row, origin))), quiet=quiet,
                excess=row["clocks"] - quiet, clock_predictions=predicted, verdict=verdict,
                hold_predictions={hold: sorted(clocks) for hold, clocks in clocks_by_hold.items()},
                matching_holds=[hold for hold, clocks in clocks_by_hold.items() if row["clocks"] in clocks],
                paths={key: sorted(value) for key, value in path_points.items()})


def resolved_clocks(result, marker_method):
    """Grade agreement across all projected slots, priorities and holds."""
    predictions = result["clock_predictions"]
    if marker_method in ("service", "local service") and len(predictions) == 1:
        return predictions[0]
    return None


def established_high_shelf(row, fitted_service):
    """Select the original ADR1 high shelf using only physical slot witnesses."""
    if not fitted_service or not 80 <= row["length"] <= 82:
        return None
    paths = row["admission"]["paths"]
    if set(paths) != {"prior-write"} or any(not 30 <= age <= 33 for _, _, age, _, _ in paths["prior-write"]):
        return None
    # All admissible slots in the interior give the same cost with the
    # original ADR1 placement's independently qualified 54-slot hold.
    expected, = {clocks for _, _, _, hold, clocks in paths["prior-write"] if hold == 54}
    return expected


def match_rows(rows):
    index = defaultdict(list)
    for row in rows:
        if "admission" in row and not row.get("isolated"):
            index[row.get("stopped", False), row["length"], row["phase"]].append(row)
    controls = defaultdict(list)
    for (stopped, length, phase), later in index.items():
        cohorts = [("adjacent-prefix", index.get((stopped, length - 1, phase), ()))]
        if stopped:
            cohorts.append(("active-to-stopped", index.get((False, length, phase), ())))
        for kind, earlier in cohorts:
            for a in earlier:
                for b in later:
                    lo, hi = merge_interval(a["admission"]["slots"], b["admission"]["slots"])
                    if lo <= hi:
                        controls[kind].append(dict(rows=[a["index"], b["index"]], phase=phase, slots=[lo, hi],
                                                   exact_slot=a["admission"]["slots"] == b["admission"]["slots"]
                                                   == [lo, lo], clocks=b["clocks"] - a["clocks"],
                                                   excess=b["admission"]["excess"] - a["admission"]["excess"]))
    return dict(controls)


def analyze(packet):
    rows = packet["rows"]
    origin = rows[0]["edge"][0]
    report = {}
    for index, row in enumerate(rows):
        row["index"] = index
    for stopped in sorted({row.get("stopped", False) for row in rows}):
        visits = [row for row in rows if row.get("stopped", False) == stopped]
        windows, clock = clock_windows(visits, origin, stopped)
        outcomes, grades = Counter(), Counter()
        exact, resolved = Counter(), Counter()
        contrasts = defaultdict(Counter)
        prior_offsets = defaultdict(set)
        for row in visits:
            grades[row["grade"]] += 1
            if (row["marker"] or row["delay"] < 0 or row.get("mask_control") or
                    not row.get("isolated") and row["state"] != 1):
                continue
            row["admission"] = model(row, windows[row["index"]], origin)
            result = row["admission"]
            clocks = resolved_clocks(result, clock["method"])
            if clocks is not None:
                result["resolved_clocks"] = clocks
                resolved["pass" if row["clocks"] == clocks else "fail"] += 1
            expected = established_high_shelf(row, not packet["admission"] and clock["method"] == "service")
            if expected is not None:
                result["high_shelf_clocks"] = expected
                exact["pass" if row["clocks"] == expected else "fail"] += 1
            outcomes[result["verdict"]] += 1
            if row.get("isolated"):
                contrasts["isolated-lw"][result["verdict"]] += 1
            else:
                for path, contacts in result["paths"].items():
                    prior_offsets[path].update(age for _, _, age, _, _ in contacts)
            if row["grade"] == 2:
                contrasts["high-shelf"][result["verdict"]] += 1
        report["stopped" if stopped else "active"] = dict(
            clock=clock, outcomes=dict(outcomes), grades=dict(grades),
            exact_resolved=dict(resolved), exact_high_shelf=dict(exact),
            controls={arm: dict(counts) for arm, counts in contrasts.items()},
            prior_offsets={path: sorted(offsets) for path, offsets in prior_offsets.items()},
            mask_controls=[dict(index=r["index"], before=r["mask_before"][1] & FULL_MASK,
                                after=r["mask_after"][1] & FULL_MASK, holds_for_after_mask={
                                    bank: 54 + 2 * bool(r["mask_after"][1] & group)
                                    for bank, group in enumerate(REFRESH_GROUPS)})
                           for r in visits if r.get("mask_control")],
        )
    packet["admission_matches"] = match_rows(rows)
    return report


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="check the fixture, guest and resolved host predictions")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        mailbox = None
        if raw.startswith(b"ASMB"):
            mailbox, raw = decode_mailbox(raw)
        packet = decode(raw)
        if (not packet["epoch"] or not packet["rows"] or mailbox and
                (mailbox["id"] != 1589 or mailbox["status"] or mailbox["parameter"] not in (5, 6, 7, 8))):
            raise ValueError("Expected a continuous ADR1 epoch or admission scope")
        packet["mailbox"] = mailbox
        packet["admission_report"] = analyze(packet)
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        for mode, report in packet["admission_report"].items():
            print(f'{mode}: {report["clock"]["method"]}, {report["outcomes"]}, '
                  f'guest grades {report["grades"]}, exact resolved {report["exact_resolved"]}, '
                  f'exact high shelf {report["exact_high_shelf"]}')
        if args.check:
            for row in packet["rows"]:
                result = row.get("admission", {})
                for prediction in ("resolved_clocks", "high_shelf_clocks"):
                    if prediction in result and result[prediction] != row["clocks"]:
                        raise ValueError(f'ADR1 row {row["index"]} issue phase {row["issue_phase"]} '
                                         f'expected {result[prediction]} clocks, got {row["clocks"]}')
        if args.check and (packet["complete"] != packet["expected"] or packet["flags"] or
                           any(not row["phase_ok"] or row["flags"] for row in packet["rows"]) or
                           mailbox and not passing_result(mailbox["result"])):
            raise ValueError("ADR1 capture failed its fixture or guest verdict")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
