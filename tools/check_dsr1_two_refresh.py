"""Decode DSR1 clean-store prefixes across consecutive refresh opportunities."""

import argparse
from collections import Counter, defaultdict
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from check_ri_dirty_restart import PERIOD, cycles, half, relative
from check_ri_dirty_single import Q, project, rate_bounds
from dsr1_terminal_slots import marker_constraint, marker_rates
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s40I")
ROW_V16 = Struct(">27I")
ROW = Struct(">28I")
MARKER = Struct(">54I")
BANK = 0x10000
PHASES = (1, 4)
ARMS = ("clean", "even dirty", "odd dirty")
QUIET = (1, 2, 39, 40, 41, 49, 50, 51, 52, 53, 54, 55, 56)
CUTS = (50, 51, 52, 53, 54, 55, 56, 131, 132, 128, 129, 130, 133, 134, 135, 144)
LEADS = (659, 664, 669, 674, 679, 684, 689)
QUIET_LEAD = 554
SCOUT_CUTS = (50, 51, 52, 53, 54, 55, 56, 128, 129, 130, 131, 132, 133, 134, 135, 144)
SCOUT_LEADS = ((640, 655, 670, 685, 700, 715, 730), (627, 637, 647, 657, 667, 677, 687))
PLANNED_ROWS = 2 * (len(ARMS) + len(PHASES) * (len(QUIET) + len(LEADS) * len(CUTS) * len(ARMS)))
MARKERS_PER_BANK = 183
LINES = 144
SECOND_CUT = 128


def schedule(cuts, leads, quiet_lead):
    for bank in range(2):
        for arm in range(len(ARMS)):
            yield bank, 0, arm, 0, 0, 1
        for phase in PHASES:
            for length in QUIET:
                yield bank, phase, 0, length, quiet_lead, 0
        for phase in PHASES:
            for lead in leads:
                for length in cuts:
                    for arm in range(len(ARMS)):
                        yield bank, phase, arm, length, lead, 0


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2467, 0, "DSR1"):
            raise ValueError("Expected a #2467 DSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DSR1 two-refresh header")
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, complete, expected, stride, elapsed = h[:8]
    code, store, target, origin, count, initial_ri, final_ri, busy_before, busy_after = h[8:17]
    layout = ROW_V16 if version == 16 else ROW
    marker_offset = HEADER.size + PLANNED_ROWS * layout.size
    if (magic != b"DSR1" or version not in (16, 17) or profile not in (29, 30) or expected != PLANNED_ROWS or
            stride != layout.size or complete > expected or count > 2 * MARKERS_PER_BANK or
            len(data) != marker_offset + count * MARKER.size or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Invalid DSR1 two-refresh packet layout or selector")
    if version == 16:
        first_active = 0 if profile == 30 else len(ARMS) + len(PHASES) * len(QUIET)
        first_lead = layout.unpack_from(data, HEADER.size + first_active * layout.size)[5]
        leads = next((series for series in SCOUT_LEADS if first_lead in series), None)
        if leads is None:
            raise ValueError("Unknown DSR1 scout schedule")
        cuts, quiet_lead = SCOUT_CUTS, 520
    else:
        cuts, leads, quiet_lead = CUTS, LEADS, QUIET_LEAD
    plan = list(schedule(cuts, leads, quiet_lead))
    if profile == 30:
        plan.reverse()
    rows = []
    for index, w in enumerate(layout.iter_unpack(data[HEADER.size:HEADER.size + complete * layout.size])):
        bank, phase, arm, lines, bad = w[:5]
        model = 0 if version == 16 else w[5]
        s = w[5:] if version == 16 else w[6:]
        lead, limit, epoch, control = s[:4]
        if (bank, phase, arm, lines, lead, control) != plan[index] or limit != target + 16 * lines:
            raise ValueError(f"Unexpected plan at row {index}")
        anchor, grid, opening, closing, post, masks, errors, done = (
            s[4:7], s[7], s[8:11], s[11:14], s[14:17], s[17:20], s[20], s[21])
        rows.append(dict(index=index, bank=bank, phase=phase, arm=arm, lines=lines, lead=lead,
                         flags=bad, control=bool(control), grid=grid, epoch=epoch, anchor=anchor,
                         open=opening, close=closing, post=post, masks=masks, errors=errors,
                         done=done, model=model, clocks=cycles(opening, closing) if done == 1 else None))
    markers = []
    for index, w in enumerate(MARKER.iter_unpack(data[marker_offset:])):
        bad, *w = w
        bank, number = divmod(index, MARKERS_PER_BANK)
        if profile == 30:
            bank ^= 1
        phase, recorded_bank, offset = w[42], w[44], relative(w[45], 0)
        step = number // 3
        if (w[41], phase, recorded_bank, offset, w[52]) != (
                origin, number % 3 + 3 * (step & 1), BANK * bank, -48 + 17 * step % 61, PERIOD):
            raise ValueError(f"Unexpected ROS1 marker {index}")
        markers.append(dict(marker=True, index=index, number=number, bank=bank, flags=bad, phase=phase,
                            stamp=w[27:33], value=w[36], stage=w[40],
                            pre=[w[j:j + 3] for j in range(0, 12, 3)],
                            post=[w[j:j + 3] for j in range(12, 21, 3)],
                            confirm=[w[j:j + 3] for j in range(21, 27, 3)]))
    return dict(version=version, profile=profile, flags=flags, complete=complete, expected=expected, elapsed=elapsed,
                quiet_lead=quiet_lead,
                code=code, store=store, target=target, origin=origin, ri=(initial_ri, final_ri),
                busy=(busy_before, busy_after), result=mailbox["result"] if mailbox else None,
                video=dict(saved=h[17:25], before=h[25:33], restored=h[33:41]),
                rows=rows, markers=markers)


def clock_bounds(packet, *, terminal_strobes=False):
    """Keep all stream anchors and each fifth marker's last edge out of the fit."""
    rows = [r for r in packet["rows"] if r["done"] == 1 and not r["flags"] & ~2048]
    markers = [r for r in packet["markers"] if r["stage"] and not r["flags"]]
    if not rows or not markers:
        raise ValueError("Missing valid store or marker observations")
    zero = rows[0]["anchor"][0]
    samples = []
    for row in rows:
        lo, hi, bank = row["anchor"]
        samples.append((relative(lo, zero), relative(hi, zero) + 1, bank, row, True, True))
    for mark in markers:
        for kind in ("pre", "post"):
            for j, (lo, bank, hi) in enumerate(mark[kind]):
                samples.append((relative(lo, zero), relative(hi, zero) + 1, bank, mark,
                                kind == "pre" and j == 3, kind == "post" and j == 2 and mark["number"] % 5 == 4))
    samples.sort(key=lambda entry: entry[0] + entry[1])
    last = None
    ordinal = 0
    training, withheld = [], []
    for lo, hi, ri, owner, pivot, held in samples:
        midpoint = (lo + hi) / 2
        if last is not None:
            delta = midpoint - last
            steps = round(delta / PERIOD)
            if steps < 0 or abs(delta - steps * PERIOD) > 384:
                raise ValueError(f"Could not label a BANK opportunity at Count offset {lo}")
            ordinal += steps
        last = midpoint
        observation = (ordinal, lo, hi)
        (withheld if held else training).append(observation)
        if pivot:
            owner["opportunity"] = ordinal + 1
            owner["previous_bank"] = int(bool(ri & BANK))
    rates = rate_bounds(training)
    if rates is None:
        raise ValueError("Independent ROS1 BANK brackets have no common period")
    queries = {r["opportunity"] + step for r in rows for step in (0, 1)}
    queries.update(n for n, _, _ in withheld)
    projections = project(training, (rates[0] - 1, rates[1] + 1), queries)
    misses = [(n, lo, hi) for n, lo, hi in withheld if projections[n][0] > hi * Q or projections[n][1] < lo * Q]
    for row in rows:
        opened = 2 * relative(row["open"][2], zero) + half(row["open"])
        row["absolute_cpu"] = opened
        row["edges"] = [[2 * edge / Q - opened for edge in projections[row["opportunity"] + step]]
                        for step in (0, 1)]
    for mark in markers:
        mark["absolute_cpu"] = 2 * relative(mark["stamp"][0], zero) + half(mark["stamp"]) + 9
    constraints = [(mark, marker_constraint(mark)) for mark in markers]
    strobe_training = [edge for mark, edge in constraints if mark["number"] % 5 != 4]
    strobe_holdout = [(mark, edge) for mark, edge in constraints if mark["number"] % 5 == 4]
    strobe_rate = marker_rates(strobe_training)
    held_windows = project(strobe_training, strobe_rate, {edge[0] for _, edge in strobe_holdout})
    strobe_misses = [mark["index"] for mark, (n, lo, hi) in strobe_holdout
                     if held_windows[n][0] > hi * Q or held_windows[n][1] < lo * Q]
    def strobe_steps(row):
        # Include the first possible transition after the post-drain read.
        if terminal_strobes:
            through = row["terminal_clocks"] // (2 * PERIOD)
            if through > 256:
                raise ValueError("Store trace exceeds the supported projection window")
            return range(through + 3)
        return range(2)

    strobe_queries = {r["opportunity"] + step for r in rows for step in strobe_steps(r)}
    strobe_windows = project(strobe_training, strobe_rate, strobe_queries)
    for row in rows:
        row["strobes"] = [[float(edge / Q - 2 * row["absolute_cpu"]) for edge in strobe_windows[row["opportunity"] + step]]
                         for step in strobe_steps(row)]
    return dict(period=[rate / Q for rate in rates], training=len(training), withheld=len(withheld),
                contradictions=misses, strobe_period=[float(rate / (4 * Q)) for rate in strobe_rate],
                strobe_withheld=len(strobe_holdout), strobe_contradictions=strobe_misses)


def quiet_half(lines):
    return 99 * lines - 1 + 15 * (lines > 40)


def terminal(lines, slots, holds):
    """Propagate the first refresh stall into the subsequent RCP offers."""
    delay, previous = 0, -33
    collisions = []
    for index in range(lines):
        demand = 33 * index + 5 * (index > 40) + delay
        event = len(collisions)
        if event < 2 and slots[event] <= demand:
            wait = holds[event] + max(slots[event], previous + 12) - demand
            delay += wait
            demand += wait
            collisions.append((index + 1, wait))
        previous = demand
    return (quiet_half(lines) + 3 * delay) // 2, collisions


def slot_pairs(row, rates, rounded):
    first, second = row["strobes"]
    periods = tuple(4 * r for r in rates)
    if rounded:
        # The ROM resolves these projections to half CPU clocks.
        # Keep the fractional fit separately as a diagnostic of
        # the remaining aperture, never as an extra precision gate.
        first, second, periods = [(floor(lo), ceil(hi)) for lo, hi in (first, second, periods)]
    for a in range(ceil((first[0] - 1) / 3), ceil((first[1] - 1) / 3) + 1):
        # ceil((x - 1) / 3) = a on the physical aperture (3a - 2, 3a + 1].
        lo = max(first[0], 3 * a - 2) + periods[0]
        hi = min(first[1], 3 * a + 1) + periods[1]
        for b in range(ceil((second[0] - 1) / 3), ceil((second[1] - 1) / 3) + 1):
            if max(lo, second[0], 3 * b - 2) <= min(hi, second[1], 3 * b + 1):
                yield a, b


def score_stream(packet):
    rows = [r for r in packet["rows"] if "strobes" in r]
    rates = packet["clock"]["strobe_period"]
    first_controls = defaultdict(set)
    cohorts = defaultdict(dict)
    verdicts, contradictions = Counter(), []
    for row in rows:
        if row["lead"] == packet["quiet_lead"]:
            window = {quiet_half(row["lines"]) // 2}
        else:
            bank, phase, arm, lines = (row[k] for k in ("bank", "phase", "arm", "lines"))
            holds = (54 + 2 * (arm == 1 + bank), 54 + 2 * (arm == 2 - bank))
            slots = tuple(slot_pairs(row, rates, rounded=True))
            fine_slots = set(slot_pairs(row, rates, rounded=False))
            fine = {terminal(lines, pair, holds)[0] for pair in fine_slots}
            window = set()
            possibilities = {}
            for pair in slots:
                clocks, events = terminal(lines, pair, holds)
                _, full = terminal(LINES, pair, holds)
                if len(full) != 2:
                    raise ValueError(f"Strobe projection reaches outside both opportunities at row {row['index']}")
                window.add(clocks)
                possibilities[pair] = (clocks, full[0][0], full[0][1], full[1][0])
                if lines == 56 and pair in fine_slots and len(events) == 1 and clocks == row["clocks"]:
                    first_controls[bank, phase, arm, pair[0]].add(events[0][1])
            row["opportunities"] = [
                dict(slots=pair, clocks=values[0], first_line=values[1], first_wait_slots=values[2],
                     second_line=values[3]) for pair, values in sorted(possibilities.items())]
            row["fractional_predictions"] = sorted(fine)
            cohorts[bank, phase, row["lead"], lines][arm] = (row, possibilities, fine_slots)
        row["predicted_clocks"] = sorted(window)
        verdict = ("contradiction" if row["clocks"] not in window else
                   "unresolved" if len(window) > 1 else "unique")
        row["verdict"] = verdict
        verdicts[verdict] += 1
        if verdict == "contradiction":
            contradictions.append(row["index"])

    supported, comparisons = Counter(), []
    for (bank, phase, lead, length), arms in sorted(cohorts.items()):
        if length < SECOND_CUT or 0 not in arms:
            continue
        clean, clean_cases, clean_fine = arms[0]
        for arm, (row, cases, fine) in arms.items():
            checked = []
            for slots, (_, _, wait, second) in sorted(cases.items()):
                if wait in first_controls[bank, phase, arm, slots[0]]:
                    checked.append(second)
            row["second_lines_from_matched_first"] = sorted(set(checked))
            supported["all" if checked and len(checked) == len(cases) else
                      "some" if checked else "unmatched"] += 1
            if not arm:
                continue
            changes = set()
            supported_changes = set()
            for slots in clean_fine & fine & clean_cases.keys() & cases.keys():
                baseline, _, _, clean_second = clean_cases[slots]
                predicted, _, _, second = cases[slots]
                if second != clean_second and baseline == clean["clocks"] and predicted == row["clocks"]:
                    changes.add((clean_second, second))
                    if (clean_cases[slots][2] in first_controls[bank, phase, 0, slots[0]] and
                            cases[slots][2] in first_controls[bank, phase, arm, slots[0]]):
                        supported_changes.add((clean_second, second))
            if changes:
                comparisons.append(dict(clean=clean["index"], donor=row["index"], bank=bank,
                                        phase=phase, lead=lead, prefix=length, second_lines=sorted(changes),
                                        first_prefix_matches=sorted(supported_changes)))
    aperture_residuals = [r["index"] for r in rows if r["verdict"] != "contradiction" and
                          "fractional_predictions" in r and r["clocks"] not in r["fractional_predictions"]]
    return dict(outcomes=dict(verdicts), contradictions=contradictions, aperture_residuals=aperture_residuals,
                first_prefix_support=dict(supported), matched_second_changes=comparisons)


def verify_fixture(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or
            len(packet["markers"]) != 2 * MARKERS_PER_BANK or any(packet["busy"]) or
            packet["video"]["saved"] != packet["video"]["restored"] or
            packet["result"] not in (None, [1, 0, 0, 0])):
        raise ValueError("Incomplete or rejected DSR1 two-refresh scope")
    for row in packet["rows"]:
        if row["flags"] or row["done"] != (2 if row["control"] else 1):
            raise ValueError(f"Invalid hardware fixture at row {row['index']}")
        if row["control"] or packet["version"] == 16:
            continue
        planned = row["grid"] + row["lead"]
        goal = (planned + (row["phase"] // 2 - (planned - packet["origin"]) % (1 << 32) % 3) % 3)
        if (((row["open"][2] - goal) % (1 << 32)) or
                row["epoch"] and relative(row["grid"], row["epoch"]) % (3 * PERIOD) or
                row["model"] not in (1, 2)):
            raise ValueError(f"Unqualified opening or missing ROM timing grade at row {row['index']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        rows = packet["rows"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"{len(packet['markers'])} ROS1 markers, flags {packet['flags']:#x}")
        if any(r["flags"] for r in rows):
            print("Row flags:", dict(Counter(r["flags"] for r in rows)))
        if any(r["flags"] for r in packet["markers"]):
            print("Marker flags:", dict(Counter(r["flags"] for r in packet["markers"])))
        masks = [r for r in rows if r["control"]]
        for r in masks:
            print(f"BANK {r['bank']} {ARMS[r['arm']]} setup and two edges",
                  [f"{mask & 0xff00:#06x}" for mask in r["masks"]])
        quiet = defaultdict(set)
        for row in rows:
            if row["lead"] == packet["quiet_lead"] and row["clocks"] is not None:
                quiet[row["phase"], row["lines"]].add(row["clocks"])
        for phase in PHASES:
            print(f"Phase {phase} quiet:", [sorted(quiet[phase, length]) for length in QUIET])
        packet["clock"] = clock_bounds(packet)
        print("Independent period:", packet["clock"]["period"], "Count per opportunity,",
              len(packet["clock"]["contradictions"]), "held-out contradictions")
        print("ROS1 strobe period:", packet["clock"]["strobe_period"], "Count per opportunity,",
              len(packet["clock"]["strobe_contradictions"]), "held-out contradictions")
        packet["predictions"] = score_stream(packet)
        predictions = packet["predictions"]
        print("Exact prediction classes:", predictions["outcomes"])
        print("Later cuts with matching first-edge controls:", predictions["first_prefix_support"])
        for comparison in predictions["matched_second_changes"]:
            print("Matched change at the second edge:", comparison)
        for index in predictions["aperture_residuals"]:
            row = packet["rows"][index]
            print(f"Fractional projection contradiction at row {index}: observed {row['clocks']}, "
                  f"fractional {row['fractional_predictions']}, half-clock {row['predicted_clocks']}")
        for index in predictions["contradictions"]:
            row = packet["rows"][index]
            print(f"Contradiction at row {index}: observed {row['clocks']}, predicted {row['predicted_clocks']}")
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.check:
            verify_fixture(packet)
            if (packet["clock"]["contradictions"] or packet["clock"]["strobe_contradictions"] or
                    predictions["contradictions"]):
                raise ValueError("DSR1 two-refresh clock or timing contradiction")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
