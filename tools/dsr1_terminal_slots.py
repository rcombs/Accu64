"""Predict DSR1 v15 terminal service from independent RI register brackets."""

from collections import Counter
from math import ceil, inf

from check_ri_collision import BANK
from check_ri_dirty_restart import cycles
from check_ri_dirty_single import Q, project
from ros_slot_fit import add_bound, compatible_slots


def marker_constraint(row):
    residue = row["phase"] % 3
    extra = cycles(row["stamp"][:3], row["stamp"][3:]) - (25 + (residue == 1))
    old = row["previous_bank"]
    new = bool(row["value"] & BANK) != old
    retained = bool(row["confirm"][0][1] & BANK) == old
    spans = compatible_slots(residue, extra, new)
    if len(spans) != 1 or retained != (not new and extra == 3):
        raise ValueError(f'Inconsistent RI timing and BANK confirmation at marker {row["index"]}')

    # The slot table and the affine edge clock use half CPU clocks.
    issue = 2 * row["absolute_cpu"] + (0, 1, -1)[residue]
    lo, hi = spans[0]
    return row["opportunity"], issue - hi if hi is not None else -inf, issue - lo if lo is not None else inf


def marker_rates(edges):
    """Intersect the period bounds implied by every pair of strobe intervals."""
    rates = (None, None)
    for i, (line, lo, hi) in enumerate(edges):
        for earlier, start, stop in edges[:i]:
            if lo != -inf and stop != inf:
                rates = add_bound(rates, (line, lo), (earlier, stop), False)
            if rates is not None and start != -inf and hi != inf:
                rates = add_bound(rates, (earlier, start), (line, hi), False)
            if rates is None:
                raise ValueError(f"No common RI marker period at opportunity {line}")
    if None in rates:
        raise ValueError("RI markers do not bound the period")
    return rates[0][0] * Q, rates[1][0] * Q


def terminal_extra(lines, mixed, slot):
    """Return the RCP slots by which refresh delays the last allocating store."""
    previous = 0
    for line in range(lines):
        if mixed and line > 8:
            victim, demand = previous + 27, previous + 40
            if slot <= victim:
                return 54 + max(slot, previous + 12) - victim
            if slot <= demand:
                return 54 + max(slot, previous + 37) - demand
            previous += 47
        else:
            demand = 31 * line
            if slot <= demand:
                return 54 + max(slot, demand - 19) - demand
            previous = demand
    return 0


def score_terminal(rows):
    marks = [(r, marker_constraint(r)) for r in rows if r["marker"]]
    training = [edge for r, edge in marks if r["number"] % 5 != 4]
    held = [(r, edge) for r, edge in marks if r["number"] % 5 == 4]
    train_rate = marker_rates(training)
    held_windows = project(training, train_rate, {line for _, (line, _, _) in held})
    holdouts = Counter()
    for row, (line, lo, hi) in held:
        before, after = held_windows[line]
        if after < lo * Q or before > hi * Q:
            raise ValueError(f'Training clock contradicts held-out RI marker {row["index"]}')
        state = "contained" if lo * Q <= before <= after <= hi * Q else "compatible"
        row["strobe_holdout"] = state
        holdouts[state] += 1

    # The full projection can now use the checked marker constraints. RAM
    # durations and drain stamps never enter either marker clock fit.
    edges = [edge for _, edge in marks]
    rates = marker_rates(edges)
    stream = [r for r in rows if not r["marker"]]
    windows = project(edges, rates, {r["opportunity"] for r in stream})
    verdicts, contradictions = Counter(), []
    for row in stream:
        opening = 2 * row["absolute_cpu"]
        bound = [edge / Q - opening for edge in windows[row["opportunity"]]]
        first, last = (ceil((edge - 1) / 3) for edge in bound)
        lines, mixed = row["lines"], row["mixed"]
        dirty_lines = max(lines - 9, 0) if mixed else 0
        quiet_half = 93 * lines + 48 * dirty_lines
        final_demand = 248 + 47 * (dirty_lines - 1) + 40 if dirty_lines else 31 * (lines - 1)
        predictions = sorted({(quiet_half + 3 * terminal_extra(lines, mixed, slot) - 1) // 2 - row["quiet"]
                              for slot in range(first, last + 1)})
        state = ("contradiction" if row["excess"] not in predictions else
                 "unique" if len(predictions) == 1 else "compatible")
        verdicts[state] += 1
        row["terminal_slots"] = dict(window=[first, last], edge_from_opening_half_clocks=list(map(str, bound)),
                                     final_demand=final_demand,
                                     predicted_excess=predictions, verdict=state)
        if state == "contradiction":
            contradictions.append(row["index"])
    return dict(training=len(training), holdouts=dict(holdouts), period_cpu=[float(r / (2 * Q)) for r in rates],
                outcomes=dict(verdicts), contradictions=contradictions)
