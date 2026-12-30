#!/usr/bin/env python3
"""Decode cold full-line store prefixes and independently fit their first BANK edge."""

import argparse
from collections import defaultdict
from itertools import product
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from check_dsr1_two_refresh import BANK, HEADER, MARKER, MARKERS_PER_BANK, clock_bounds
from check_pi_read_admission import passing_result
from check_ri_dirty_restart import PERIOD, cycles, half, relative
from scope_mailbox import decode as decode_mailbox

ROW = Struct(">4I2i33I")
SHORT, QUIET, SHIFTED = 32, 768, 1536
CUTS = (SHORT, 511, 512, 513, 1024, 4096, 8192)
SHIFTED_CUTS = (SHORT, 511, 511, 512, 512, 513, 513, 1024, 4096, 8192, 8192)
PHASES = (1, 4)
LOCAL_PERIODS = 768
CROSS_FULL, CROSS_CUT, CROSS_FOCUS, CROSS_EDGE = (35, 36), (37, 38), (39, 40), (41, 42)
CROSS_LEADS = (759, 762, 765, 768, 771, 774, 777)
CROSS_LENGTHS = (46, 47, 48, 49, 124, 125, 126, 127, 128, 511, 512, 513, 4096, 8192)
FOCUS_LENGTHS = (128, 511, 512, 513, 2048, 4096, 8192)
EDGE_LENGTHS = (128, 207, 287, 367, 447, 511, 8192)


def crossover_plan(profile):
    openings = list(product(CROSS_LEADS, PHASES))
    for bank in range(2):
        for cold in (0, 1):
            yield bank, 4, QUIET, SHORT, cold, 0
        if profile in CROSS_FULL:
            for repeat in range(5):
                for lead, phase in openings:
                    yield bank, phase, lead, 8192, 1, int(repeat > 0)
        elif profile in CROSS_CUT:
            for lead, phase in openings[5:10]:
                for lines in CROSS_LENGTHS:
                    yield bank, phase, lead, lines, 1, 0
        else:
            cuts = EDGE_LENGTHS if profile in CROSS_EDGE else FOCUS_LENGTHS
            for repeat in range(10):
                for lines in cuts:
                    yield bank, 4, QUIET - 3, lines, 1, int(repeat > 0)


def schedule(version, profile):
    if version == 4:
        plan = list(crossover_plan(profile))
        return plan if profile & 1 else plan[::-1]
    quiet = 512 if version == 1 else QUIET
    cuts = ((quiet, CUTS), (SHIFTED, SHIFTED_CUTS if version == 3 else CUTS))
    plan = [(bank, phase, lead, lines, cold, int(i > 0 and series[i - 1] == lines))
            for bank in range(2) for phase in PHASES for lead, series in cuts
            for i, lines in enumerate(series) for cold in (0, 1)]
    return plan[::-1] if profile == 32 else plan


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2467, 0, "DFS1"):
            raise ValueError("Expected a #2467 DFS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DFS1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, complete, expected, marker_count, elapsed = h[:8]
    code, entry, store, target, origin, initial_ri, final_ri, busy_before, busy_after = h[8:17]
    plan = schedule(version, profile)
    marker_offset = HEADER.size + len(plan) * ROW.size
    profiles = (*CROSS_FULL, *CROSS_CUT, *CROSS_FOCUS, *CROSS_EDGE) if version == 4 else (31, 32)
    if (magic != b"DFS1" or version not in (1, 2, 3, 4) or profile not in profiles or expected != len(plan)
            or complete > expected or marker_count > 2 * MARKERS_PER_BANK
            or len(data) != marker_offset + marker_count * MARKER.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid DFS1 packet layout or selector")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:HEADER.size + complete * ROW.size])):
        bank, phase, lines, bad, first_lo, first_hi = w[:6]
        s = w[6:]
        lead, limit, epoch, options = s[:4]
        second = False if version == 4 else bool(index % 2 if version == 3 else index % (2 * len(CUTS)))
        if ((bank, phase, lead, lines, options & 1, int(bool(options & 8))) != plan[index]
                or limit != target + 16 * lines or bool(options & 2) != second):
            raise ValueError(f"Unexpected DFS1 plan at row {index}")
        opening, landing, terminal, drain = s[8:11], s[11:14], s[14:17], s[17:20]
        rows.append(dict(index=index, bank=bank, first_bank=bank ^ 1, phase=phase,
                         count_half=half(opening), rcp_residue=phase % 3,
                         lines=lines, lead=lead, cold=bool(options & 1), repeat=bool(options & 8),
                         pair_second=second, pair_grid=bool(options & 4),
                         flags=bad, first_half_clocks=[first_lo, first_hi], epoch=epoch, grid=s[7],
                         anchor=s[4:7], open=opening, entry=landing, terminal=terminal, drain=drain,
                         post=s[20:23], prime=s[23:26], dirty_mask=s[26] & 0xff00,
                         evicted=s[27], retained=s[28], tags=s[29], i_before=s[30], i_after=s[31], done=s[32],
                         entry_clocks=cycles(opening, landing), terminal_clocks=cycles(opening, terminal),
                         drain_clocks=cycles(terminal, drain)))
    marks = []
    for index, w in enumerate(MARKER.iter_unpack(data[marker_offset:])):
        bad, *w = w
        bank, number = divmod(index, MARKERS_PER_BANK)
        if not profile & 1:
            bank ^= 1
        phase, recorded_bank, offset = w[42], w[44], relative(w[45], 0)
        step = number // 3
        if (w[41], phase, recorded_bank, offset, w[52]) != (
                origin, number % 3 + 3 * (step & 1), BANK * bank, -48 + 17 * step % 61, PERIOD):
            raise ValueError(f"Unexpected DFS1 marker {index}")
        marks.append(dict(marker=True, index=index, number=number, bank=bank, flags=bad, phase=phase,
                          stamp=w[27:33], value=w[36], stage=w[40],
                          pre=[w[j:j + 3] for j in range(0, 12, 3)],
                          post=[w[j:j + 3] for j in range(12, 21, 3)],
                          confirm=[w[j:j + 3] for j in range(21, 27, 3)]))
    return dict(version=version, profile=profile, flags=flags, complete=complete, expected=expected, elapsed=elapsed,
                code=code, entry=entry, store=store, target=target, origin=origin, ri=[initial_ri, final_ri],
                busy=[busy_before, busy_after], result=mailbox["result"] if mailbox else None,
                video=dict(saved=h[17:25], before=h[25:33], restored=h[33:41]), rows=rows, markers=marks)


def project_counts(rows, clock, *, terminal_strobes=False):
    period_lo, period_hi = [4 * period for period in clock["strobe_period"]]
    for row in rows:
        if "strobes" not in row:
            continue
        first_lo, first_hi = row["strobes"][0]
        # The new instruction image has a branch and its delay slot
        # between the last landing sample and the first SW.
        issue = row["entry_clocks"] + 11
        row["first_edge_from_sw"] = [age / 2 - issue for age in (first_lo, first_hi)]
        terminal = row["terminal_clocks"]
        drain_end = terminal + 6 + row["drain_clocks"]
        row["drained_at_clocks"] = drain_end
        row["edge_counts"] = {
            mark: [max(0, 1 + floor((2 * t - age) / period)) for age, period in (
                    (first_hi, period_hi), (first_lo, period_lo))]
            for mark, t in (("terminal", terminal), ("drain", drain_end))
        }
        if terminal_strobes:
            before, after, value = row["post"]
            half_open = half(row["open"])
            lo = 2 * relative(before, row["open"][2]) - half_open
            hi = 2 * relative(after, row["open"][2]) - half_open + 1
            parity = int(bool((value ^ row["anchor"][2]) & BANK))
            min_count = sum(edge_hi / 2 < lo for _, edge_hi in row["strobes"])
            max_count = sum(edge_lo / 2 <= hi for edge_lo, _ in row["strobes"])
            row.update(
                strobe_slots_from_open=[[ceil((bound - 1) / 3) for bound in edge] for edge in row["strobes"]],
                post_bank=dict(value=value, clocks=[lo, hi], changed=bool(parity),
                               possible_opportunities=[n for n in range(min_count, max_count + 1) if n % 2 == parity]),
            )


def project(report):
    if report["version"] < 3:
        report["clock"] = clock_bounds(report)
        project_counts(report["rows"], report["clock"])
        return

    fits = []
    for bank in range(2):
        rows = [r for r in report["rows"] if r["bank"] == bank]
        markers = [m for m in report["markers"] if m["bank"] == bank]
        crossover = report["version"] == 4
        clock = clock_bounds(dict(rows=rows, markers=markers), terminal_strobes=crossover)
        project_counts(rows, clock, terminal_strobes=crossover)
        fits.append(clock)

    report["clock"] = dict(banks=fits)
    for key in ("period", "strobe_period"):
        report["clock"][key] = [min(fit[key][0] for fit in fits), max(fit[key][1] for fit in fits)]
    for key in ("training", "withheld", "strobe_withheld"):
        report["clock"][key] = sum(fit[key] for fit in fits)
    for key in ("contradictions", "strobe_contradictions"):
        report["clock"][key] = [(bank, value) for bank, fit in enumerate(fits) for value in fit[key]]


def coordinates(row):
    return tuple(row[field] for field in ("bank", "phase", "lead", "lines", "cold"))


def compare(key, left, right):
    a, b = (r["strobes"][0] for r in (left, right))
    rom_a, rom_b = (r["first_half_clocks"] for r in (left, right))
    slots = [[ceil((age - 1) / 3) for age in bounds] for bounds in (a, b)]
    separation = max(abs(a[0] - b[1]), abs(a[1] - b[0]))
    return dict(plan=key, indices=[left["index"], right["index"]], repeats=[left["repeat"], right["repeat"]],
                first_half_clocks=[a, b], rom_first_half_clocks=[rom_a, rom_b],
                fractional_overlap=max(a[0], b[0]) <= min(a[1], b[1]),
                rom_overlap=max(rom_a[0], rom_b[0]) <= min(rom_a[1], rom_b[1]),
                slots=slots, same_first_slot=slots[0][0] == slots[0][1] == slots[1][0] == slots[1][1],
                maximum_separation_half_clocks=separation, within_one_rcp_clock=separation <= 3,
                terminal_clocks=[left["terminal_clocks"], right["terminal_clocks"]],
                terminal_delta=right["terminal_clocks"] - left["terminal_clocks"])


def paired(forward, reverse):
    """Compare all reciprocal visits with the same plan, including independent repeats."""
    if ((forward["profile"], reverse["profile"]) not in ((31, 32), CROSS_FULL, CROSS_CUT, CROSS_FOCUS, CROSS_EDGE) or
            forward["version"] != reverse["version"]):
        raise ValueError("Expected matching DFS1 forward and reverse packet versions")
    rows = defaultdict(lambda: ([], []))
    for order, report in enumerate((forward, reverse)):
        for row in report["rows"]:
            if "strobes" in row:
                rows[coordinates(row)][order].append(row)
    return [compare(key, a, b) for key, cohort in rows.items() for a, b in product(*cohort)]


def local_comparisons(report):
    rows = report["rows"]
    warm_cold = []
    visits = defaultdict(dict)
    for first, second in zip(rows[::2], rows[1::2]):
        if "strobes" in first and "strobes" in second:
            warm, cold = (second, first) if first["cold"] else (first, second)
            comparison = compare(coordinates(warm)[:-1], warm, cold)
            comparison["anchor_distance_count"] = (second["anchor"][1] - first["anchor"][1]) % (1 << 32)
            comparison["projected"] = second["pair_grid"]
            warm_cold.append(comparison)
    for row in rows:
        if "strobes" in row:
            visits[coordinates(row)][row["repeat"]] = row
    repeats = [compare(key, cohort[False], cohort[True]) for key, cohort in visits.items() if len(cohort) == 2]
    return dict(warm_cold=warm_cold, repeats=repeats)


def check(report):
    vi_words = 7 if report["version"] == 4 else 8
    if (report["flags"] or report["complete"] != report["expected"] or len(report["markers"]) != 366
            or any(report["busy"]) or report["video"]["saved"][:vi_words] != report["video"]["restored"][:vi_words]
            or report["result"] is not None and not passing_result(report["result"])):
        raise ValueError(f"DFS1 scope failed with flags {report['flags']:#x}")
    if report["version"] == 4 and (
            (report["code"], report["entry"], report["store"], report["target"]) !=
            (0x801a6000, 0x801a6400, 0x801a6440, 0x80220580) or
            report["video"]["before"] != (0, 0, 2047, 0, 0, 0x03ff0000, 1023, 0)):
        raise ValueError("DFS1 crossover changed the qualified store layout or stopped VI settings")
    if "clock_error" in report:
        raise ValueError(report["clock_error"])
    if (report["clock"]["contradictions"] or report["clock"]["strobe_contradictions"]
            or not report["clock"]["strobe_withheld"]):
        raise ValueError("DFS1 marker or BANK-bracket holdout failed")
    for i, row in enumerate(report["rows"]):
        resident = min(row["lines"], 512)
        lo, hi = row["first_half_clocks"]
        fine_lo, fine_hi = row["strobes"][0]
        phase = 2 * ((row["open"][2] - report["origin"]) % (1 << 32) % 3) + half(row["open"])
        if (row["flags"] or row["done"] != 1 or row["dirty_mask"] or phase != row["phase"]
                or row["previous_bank"] != row["bank"]
                or (row["evicted"], row["retained"], row["tags"]) != (row["lines"] - resident, resident, resident)
                or not 0 < lo <= hi or lo > fine_hi or hi < fine_lo):
            raise ValueError(f"DFS1 row {row['index']} failed")
        if report["version"] == 3:
            epoch = report["rows"][i - 1]["anchor"][1] if row["pair_second"] else 0
            gap = (row["grid"] - epoch) % (1 << 32)
            anchor = row["anchor"][1]
            valid = (row["pair_second"] and 0 < gap <= LOCAL_PERIODS * PERIOD and gap % PERIOD == 0
                     and abs(relative(row["grid"], anchor)) <= 64) if row["pair_grid"] else row["grid"] == anchor
            if row["epoch"] != epoch or not valid:
                raise ValueError(f"DFS1 row {row['index']} has an invalid local grid")
        if report["version"] == 4 and (row["pair_grid"] or row["epoch"] or row["grid"] != row["anchor"][1]):
            raise ValueError(f"DFS1 row {row['index']} did not launch from its own BANK edge")
        if report["version"] >= 2:
            quiet = row["lead"] == QUIET and row["lines"] == SHORT
            shifted = row["lead"] == SHIFTED and row["lines"] == SHORT
            if (row["entry_clocks"] != (55 if row["cold"] else 5) or row["drain_clocks"] != 2
                    or quiet and (row["terminal_clocks"] != 1598 + 51 * row["cold"]
                                  or row["edge_counts"]["drain"] != [0, 0])
                    or shifted and row["edge_counts"]["terminal"] != [1, 1]):
                raise ValueError(f"DFS1 row {row['index']} timed check failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path, help="compare a reciprocal packet at the same realized launch phase")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        try:
            project(report)
            if report["version"] == 3:
                report["local_comparisons"] = local_comparisons(report)
        except ValueError as error:
            report["clock_error"] = str(error)
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            try:
                project(reverse)
            except ValueError as error:
                reverse["clock_error"] = str(error)
            if args.check:
                check(reverse)
            if "clock_error" not in reverse:
                report["reciprocal_pairs"] = paired(report, reverse)
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
