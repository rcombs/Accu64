#!/usr/bin/env python3
"""Decode cold full-line store prefixes and independently fit their first BANK edge."""

import argparse
from collections import defaultdict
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
LEADS = {1: (512, SHIFTED), 2: (QUIET, SHIFTED)}
PHASES = (1, 4)
ROWS = 2 * len(PHASES) * 2 * len(CUTS) * 2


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
    marker_offset = HEADER.size + ROWS * ROW.size
    if (magic != b"DFS1" or version not in LEADS or profile not in (31, 32) or expected != ROWS
            or complete > expected or marker_count > 2 * MARKERS_PER_BANK
            or len(data) != marker_offset + marker_count * MARKER.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid DFS1 packet layout or selector")
    plan = tuple((bank, phase, lead, lines, cold) for bank in range(2) for phase in PHASES
                 for lead in LEADS[version] for lines in CUTS for cold in (0, 1))
    if profile == 32:
        plan = plan[::-1]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:HEADER.size + complete * ROW.size])):
        bank, phase, lines, bad, first_lo, first_hi = w[:6]
        s = w[6:]
        lead, limit, epoch, options = s[:4]
        if ((bank, phase, lead, lines, options & 1) != plan[index] or limit != target + 16 * lines
                or bool(options & 2) != (index % (2 * len(CUTS)) != 0)):
            raise ValueError(f"Unexpected DFS1 plan at row {index}")
        opening, landing, terminal, drain = s[8:11], s[11:14], s[14:17], s[17:20]
        rows.append(dict(index=index, bank=bank, first_bank=bank ^ 1, phase=phase,
                         count_half=half(opening), rcp_residue=phase % 3,
                         lines=lines, lead=lead, cold=bool(options & 1),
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
        if profile == 32:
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


def project(report):
    report["clock"] = clock_bounds(report)
    period_lo, period_hi = [4 * period for period in report["clock"]["strobe_period"]]
    for row in report["rows"]:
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


def paired(forward, reverse):
    """Compare the same plan in both orders and retain its realized edge apertures."""
    if (forward["profile"], reverse["profile"]) != (31, 32) or forward["version"] != reverse["version"]:
        raise ValueError("Expected matching DFS1 forward and reverse packet versions")
    rows = defaultdict(dict)
    for report in (forward, reverse):
        for row in report["rows"]:
            key = tuple(row[field] for field in ("bank", "phase", "lead", "lines", "cold"))
            if "strobes" in row:
                rows[key][report["profile"]] = row
    pairs = []
    for key, cohort in rows.items():
        if 31 not in cohort or 32 not in cohort:
            continue
        fwd, rev = cohort[31], cohort[32]
        a, b = (r["strobes"][0] for r in (fwd, rev))
        rom_a, rom_b = (r["first_half_clocks"] for r in (fwd, rev))
        slots = [[ceil((age - 1) / 3) for age in bounds] for bounds in (a, b)]
        pairs.append(dict(plan=key, indices=[fwd["index"], rev["index"]],
                          first_half_clocks=[a, b], rom_first_half_clocks=[rom_a, rom_b],
                          fractional_overlap=max(a[0], b[0]) <= min(a[1], b[1]),
                          rom_overlap=max(rom_a[0], rom_b[0]) <= min(rom_a[1], rom_b[1]),
                          slots=slots, same_first_slot=slots[0][0] == slots[0][1] == slots[1][0] == slots[1][1],
                          terminal_clocks=[fwd["terminal_clocks"], rev["terminal_clocks"]],
                          terminal_delta=rev["terminal_clocks"] - fwd["terminal_clocks"]))
    return pairs


def check(report):
    if (report["flags"] or report["complete"] != report["expected"] or len(report["markers"]) != 366
            or any(report["busy"]) or report["video"]["saved"] != report["video"]["restored"]
            or report["result"] is not None and not passing_result(report["result"])):
        raise ValueError(f"DFS1 scope failed with flags {report['flags']:#x}")
    if "clock_error" in report:
        raise ValueError(report["clock_error"])
    if (report["clock"]["contradictions"] or report["clock"]["strobe_contradictions"]
            or not report["clock"]["strobe_withheld"]):
        raise ValueError("DFS1 marker or BANK-bracket holdout failed")
    for row in report["rows"]:
        resident = min(row["lines"], 512)
        lo, hi = row["first_half_clocks"]
        fine_lo, fine_hi = row["strobes"][0]
        phase = 2 * ((row["open"][2] - report["origin"]) % (1 << 32) % 3) + half(row["open"])
        if (row["flags"] or row["done"] != 1 or row["dirty_mask"] or phase != row["phase"]
                or row["previous_bank"] != row["bank"]
                or (row["evicted"], row["retained"], row["tags"]) != (row["lines"] - resident, resident, resident)
                or not 0 < lo <= hi or lo > fine_hi or hi < fine_lo):
            raise ValueError(f"DFS1 row {row['index']} failed")
        if report["version"] == 2:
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
