#!/usr/bin/env python3
"""Decode DSR1 repeated stores against independent BANK clock observations."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ri_dirty_restart import HEADER, PERIOD, STREAM_QUIET, cycles, half, relative
from check_ri_dirty_single import Q, project, rate_bounds
from dsr1_terminal_slots import score_terminal
from scope_mailbox import decode as decode_mailbox

ROW = Struct(">55I")
PREFIXES = (9, 10, 11, 12, 13, 16, 24)
LEADS = (STREAM_QUIET, *range(1660, 1733, 3))
MARK_OFFSETS = 61
DISTANT_OFFSETS = (-48, -40, -32, -26, -22, -20, -18, -6, -4, 0, 6, 12)
MARKERS = 3 * MARK_OFFSETS
GROUP = 2 * len(PREFIXES) * len(LEADS) + MARKERS
BANK = 0x10000
LOAD_SLOT = 9


def marker_offset(step, version):
    index = 17 * step % MARK_OFFSETS
    if version != 14:
        return index - 48
    return DISTANT_OFFSETS[index] if index < len(DISTANT_OFFSETS) else -19 + (index - len(DISTANT_OFFSETS)) % 14


def coordinates(slot, version):
    if version == 15:
        pair, position = divmod(slot, 3)
        if position == 2 or slot == GROUP - 1:
            return pair, None, None
        plan, prefix = divmod(pair, len(PREFIXES))
        return None, plan, prefix + position * len(PREFIXES)
    markers = slot * MARKERS // GROUP
    if (slot + 1) * MARKERS // GROUP != markers:
        return markers, None, None
    plan, arm = divmod(slot - markers, 2 * len(PREFIXES))
    return None, plan, arm


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2467, 0, "DSR1"):
            raise ValueError("Expected the #2467 DSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DSR1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, complete, expected, stride, elapsed = h[:8]
    if (magic != b"DSR1" or version not in (13, 14, 15) or profile not in (27, 28) or expected != 2 * GROUP
            or complete > expected or stride != ROW.size or len(data) != HEADER.size + complete * stride
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected DSR1 continuous-clock layout or selection")
    origin = h[13]
    rows = []
    for i, full in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell = expected - 1 - i if profile == 28 else i
        group, slot = divmod(cell, GROUP)
        markers, plan, arm = coordinates(slot, version)
        marker = markers is not None
        kind, bad, *w = full
        row = dict(index=i, group=group, marker=marker, flags=bad)
        if kind != marker:
            raise ValueError(f"Unexpected clock arm at row {i}")
        if marker:
            step, residue = divmod(markers, 3)
            offset = marker_offset(step, version)
            phase = residue + 3 * (step & 1)
            planned = relative(w[45], 0)
            if (planned, w[42], w[44], w[41], w[52]) != (offset, phase, group * BANK, origin, PERIOD):
                raise ValueError(f"Unexpected marker plan at row {i}")
            stamp = w[27:33]
            realized = (2 * ((stamp[0] - origin) & 0xffffffff) + half(stamp) + LOAD_SLOT) % 6
            row.update(number=markers, phase=realized, phase_ok=realized == phase, offset=offset,
                       planned_phase=phase, stage=w[40], stamp=stamp, forecast=w[39], value=w[36],
                       sampler=w[48], load=w[49],
                       tags=w[37:39], prime=w[33:36], pre=[w[j:j + 3] for j in range(0, 12, 3)],
                       post=[w[j:j + 3] for j in range(12, 21, 3)],
                       confirm=[w[j:j + 3] for j in range(21, 27, 3)])
        else:
            mixed = arm >= len(PREFIXES)
            lines = PREFIXES[arm % len(PREFIXES)]
            lead = LEADS[plan]
            starts = 8 if mixed else 24
            if tuple(w[:8]) != (int(profile == 28), plan, arm, 4, bad, lead, lines, starts):
                raise ValueError(f"Unexpected store plan at row {i}")
            pre, op, drain, close, post, nxt = [w[j:j + 3] for j in range(8, 26, 3)]
            phase = (2 * ((op[2] - origin) & 0xffffffff) + half(op)) % 6
            baseline = (93 * lines + 48 * max(lines - starts - 1, 0) - 1) // 2
            terminal, sync = cycles(op, close), cycles(op, drain)
            row.update(lead=lead, lines=lines, mixed=mixed, phase=phase, phase_ok=phase == 4, stage=w[33],
                       pre=pre, opening=op, close=close, drain=drain, post=post, next=nxt, grid=w[34],
                       terminal=terminal, synced=sync, quiet=baseline,
                       excess=terminal - baseline, drain_excess=sync - baseline - 8,
                       i_tags=w[26:28], d_errors=w[28:30], words=w[30:33])
            if version == 15:
                anchor = w[35]
                first = mixed == (profile == 28)
                distance = relative(row["grid"], anchor)
                displacement = relative(row["grid"], pre[1])
                row.update(scheduling_origin=anchor, starts_pair=first,
                           scheduling_periods=distance // PERIOD, grid_from_pre=displacement)
                if row["stage"] and not bad:
                    if first:
                        valid = distance == displacement == 0
                    else:
                        previous = rows[-1]
                        valid = (not previous["marker"] and previous["starts_pair"]
                                 and previous["scheduling_origin"] == anchor
                                 and previous["group"] == group and previous["lead"] == lead
                                 and previous["lines"] == lines and previous["mixed"] != mixed
                                 and 0 < distance <= 32 * PERIOD and distance % PERIOD == 0
                                 and abs(displacement) <= 64)
                    if not valid:
                        raise ValueError(f"Invalid local scheduling reference at row {i}")
        rows.append(row)
    return dict(version=version, profile=profile, complete=complete, expected=expected, flags=flags, elapsed=elapsed,
                code=h[8], store=h[9], restart=h[10], target=h[11], victim=h[12], origin=origin,
                video=dict(saved=h[21:29], before=h[29:37], after=h[37:45], restored=h[45:53]),
                boot=dict(stamp=h[14], vertical=h[15], horizontal=h[16]),
                ri=h[17:19], busy=h[19:21], mailbox=mailbox, rows=rows)


def timeline(rows):
    """Label transitions by Count gaps. BANK polarity can skip a line."""
    origin = rows[0]["pre"][0][0] if rows[0]["marker"] else rows[0]["pre"][0]
    priors = []
    for row in rows:
        if row["marker"]:
            raw = [("pre", j, a, c, b) for j, (a, b, c) in enumerate(row["pre"])]
            raw += [("post", j, a, c, b) for j, (a, b, c) in enumerate(row["post"])]
        else:
            raw = [(name, 0, *row[name]) for name in ("pre", "next")]
        for kind, j, low, high, value in raw:
            held = (row["marker"] and kind == "post" and j == 2
                    or not row["marker"] and kind == "next" and row["index"] % 5 == 4)
            lo, hi = relative(low, origin), relative(high, origin) + 1
            priors.append((lo, hi, row, kind, j, value, held))
    anchors = []
    midpoint = None
    line = 0
    for lo, hi, row, kind, j, value, held in priors:
        doubled = lo + hi
        if midpoint is not None:
            gap = doubled - midpoint
            steps = (gap + PERIOD) // (2 * PERIOD)
            if steps < 1 or abs(gap - 2 * PERIOD * steps) > 400:
                raise ValueError(f"Unresolved transition ordinal at row {row['index']} {kind} {j}")
            line += steps
        midpoint = doubled
        if kind == "pre" and (not row["marker"] or j == 3):
            row.update(opportunity=line + 1, previous_bank=int(bool(value & BANK)))
        anchors.append(dict(line=line, lo=lo, hi=hi, row=row["index"], position=kind, slot=j,
                            bank=int(bool(value & BANK)), withheld=held))
    return origin, anchors


def intervals(anchors):
    return [(a["line"], a["lo"], a["hi"]) for a in anchors]


def envelope(rows, anchors):
    """Fit all training brackets and verify the withheld raw intervals."""
    train = intervals([a for a in anchors if not a["withheld"]])
    withheld = intervals([a for a in anchors if a["withheld"]])
    rates = rate_bounds(train)
    if rates is None:
        return dict(verified=False, training=len(train), withheld=len(withheld)), None
    estimates = project(train, rates, {r["opportunity"] for r in rows} | {n for n, _, _ in withheld})
    misses = [n for n, a, b in withheld if estimates[n][0] > b * Q or estimates[n][1] < a * Q]
    joint = rate_bounds(intervals(anchors))
    summary = dict(training=len(train), withheld=len(withheld), incompatible=misses,
                   verified=bool(withheld and not misses and joint), training_period=[d / Q for d in rates],
                   all_bracket_period=[d / Q for d in joint] if joint else None)
    if summary["verified"]:
        # One unit of rate resolution covers the fractional grid boundary.
        rates = joint[0] - 1, joint[1] + 1
        estimates = project(intervals(anchors), rates, {r["opportunity"] for r in rows})
    for row in rows:
        row["edge"] = [v / Q for v in estimates[row["opportunity"]]]
    return summary, rates if summary["verified"] else None


def cutoff_rates(early, late, period):
    """A same-residue old read is a lower bound and a new read an upper bound."""
    lo, hi = 2 * period[0], 2 * period[1]
    for prior_line, prior in early:
        for next_line, nxt in late:
            steps = prior_line - next_line
            # Allow one CPU clock at the CPU-visible cutoff, as in ROS1.
            difference = (prior - nxt - 2) * Q
            if steps > 0:
                lo = max(lo, -(-difference // steps))
            elif steps < 0:
                hi = min(hi, difference // steps)
            elif difference > 0:
                return None
    return (lo, hi) if lo <= hi else None


def shift(line, slope):
    a, b = line * slope[0], line * slope[1]
    return min(a, b), max(a, b)


def convex_minimum(function, bounds):
    lo, hi = bounds
    while lo < hi:
        mid = (lo + hi) // 2
        if function(mid) <= function(mid + 1):
            hi = mid
        else:
            lo = mid + 1
    return function(lo)


def cutoff_at(line, early, late, slope):
    """Extrema of the simultaneous old/new envelope over a common rate."""
    lo = convex_minimum(lambda d: max((v - 1) * Q + (line - n) * d for n, v in early), slope)
    hi = -convex_minimum(lambda d: max(-(v + 1) * Q - (line - n) * d for n, v in late), slope)
    return lo / Q, hi / Q


def cutoffs(rows, rates):
    groups = defaultdict(list)
    for row in rows:
        if not row["marker"]:
            continue
        old = row["previous_bank"]
        row["observed_update"] = int(bool(row["confirm"][0][1] & BANK)) != old
        row["new"] = int(bool(row["value"] & BANK)) != old
        if row["observed_update"]:
            groups[old, row["phase"] % 3].append(row)

    summaries, trained = [], []
    for (bank, residue), marks in sorted(groups.items()):
        early, late, withheld = [], [], []
        for mark in marks:
            point = mark["opportunity"], mark["absolute_cpu"]
            if mark["number"] % 5 == 4:
                withheld.append(mark)
            else:
                (late if mark["new"] else early).append(point)
        slope = cutoff_rates(early, late, rates) if early and late else None
        summary = dict(previous_bank=bank, residue=residue, old=len(early), new=len(late),
                       withheld=len(withheld), predicted_old=0, predicted_new=0,
                       contradictions=[], widths=[], verified=False)
        summaries.append(summary)
        if not slope:
            continue
        trained.append((bank, residue, early, late, withheld, slope, summary))
    if not trained:
        return summaries
    common = max(m[5][0] for m in trained), min(m[5][1] for m in trained)
    if common[0] > common[1]:
        return summaries
    for bank, residue, early, late, withheld, _, summary in trained:
        summary["training_period"] = [d / (2 * Q) for d in common]
        for mark in withheld:
            lo, hi = cutoff_at(mark["opportunity"], early, late, common)
            at = mark["absolute_cpu"]
            if at < lo or at > hi:
                summary["predicted_new" if at > hi else "predicted_old"] += 1
                if (at > hi) != mark["new"]:
                    summary["contradictions"].append(mark["index"])
        summary["verified"] = bool(summary["predicted_old"] and summary["predicted_new"]
                                   and not summary["contradictions"])
    # Keep the withheld predictions above tied to training only. The final
    # projection can then use their actual constraints as well.
    verified = [group for group in trained if group[-1]["verified"]]
    refined = []
    for bank, residue, early, late, withheld, _, summary in verified:
        early = early + [(r["opportunity"], r["absolute_cpu"]) for r in withheld if not r["new"]]
        late = late + [(r["opportunity"], r["absolute_cpu"]) for r in withheld if r["new"]]
        slope = cutoff_rates(early, late, rates)
        if slope:
            refined.append((bank, residue, early, late, slope, summary))
        else:
            summary["verified"] = False
    if not refined:
        return summaries
    common = max(group[4][0] for group in refined), min(group[4][1] for group in refined)
    for bank, residue, early, late, _, summary in refined:
        summary["verified"] &= common[0] <= common[1]
        if not summary["verified"]:
            continue
        summary["refined_period"] = [d / (2 * Q) for d in common]
        widths = []
        for row in rows:
            if row["marker"] or row["previous_bank"] != bank:
                continue
            lo, hi = cutoff_at(row["opportunity"], early, late, common)
            widths.append(hi - lo)
            at = row["absolute_cpu"]
            row.setdefault("read_cutoff_age", {})[residue] = [at - hi, at - lo]
        if widths:
            summary["widths"] = [min(widths), max(widths)]
            summary["within_three_cpu_clocks"] = sum(w <= 3 for w in widths)
    return summaries


def opening_delta(reference, candidate, rates):
    """Cancel the shared epoch before comparing two openings."""
    line = candidate["opportunity"] - reference["opportunity"]
    delta = (candidate["absolute_cpu"] - reference["absolute_cpu"]) * Q
    lo, hi = shift(line, (2 * rates[0], 2 * rates[1]))
    return [(delta - hi) / Q, (delta - lo) / Q]


def contrasts(rows, rates):
    pairs, first = [], []
    cells = defaultdict(dict)
    scans = defaultdict(list)
    for row in rows:
        if row["marker"] or row["lead"] == STREAM_QUIET:
            continue
        cells[row["group"], row["phase"], row["lead"], row["lines"]][row["mixed"]] = row
        scans[row["group"], row["phase"], row["lead"], row["mixed"]].append(row)
    for (group, phase, lead, lines), arms in sorted(cells.items()):
        clean, mixed = arms.get(False), arms.get(True)
        if clean is None or mixed is None or clean["previous_bank"] != mixed["previous_bank"]:
            continue
        age = opening_delta(clean, mixed, rates)
        pairs.append(dict(group=group, phase=phase, lead=lead, lines=lines,
                          rows=[clean["index"], mixed["index"]],
                          shared_scheduling_origin=clean.get("scheduling_origin") == mixed.get("scheduling_origin")
                          if "scheduling_origin" in clean else None,
                          clean_excess=clean["excess"], mixed_excess=mixed["excess"],
                          mixed_minus_clean=mixed["excess"] - clean["excess"],
                          mixed_minus_clean_sync=mixed["drain_excess"] - clean["drain_excess"],
                          opening_delta=age, equal_phase_feasible=age[0] <= 0 <= age[1],
                          within_three_cpu_clocks=max(map(abs, age)) <= 3))
    for (group, phase, lead, mixed), visits in sorted(scans.items()):
        earlier = None
        for row in sorted(visits, key=lambda r: r["lines"]):
            if row["excess"] or row["drain_excess"]:
                age = opening_delta(earlier, row, rates) if earlier is not None else None
                first.append(dict(group=group, phase=phase, lead=lead, mixed=mixed, lines=row["lines"],
                                  earlier=earlier["lines"] if earlier else None, opening_delta=age,
                                  row=row["index"], excess=row["excess"], drain_excess=row["drain_excess"],
                                  matched_previous=age is not None and max(map(abs, age)) <= 3))
                break
            earlier = row
    return pairs, first


def analyze(packet):
    rows = [row for row in packet["rows"] if row["stage"] and row["phase_ok"] and not row["flags"]]
    if not rows:
        return
    origin, anchors = timeline(rows)
    for row in rows:
        if row["marker"]:
            stamp = row["stamp"]
            row["absolute_cpu"] = 2 * relative(stamp[0], origin) + half(stamp) + LOAD_SLOT
        else:
            stamp = row["opening"]
            row["absolute_cpu"] = 2 * relative(stamp[2], origin) + half(stamp)
    if packet["version"] == 15:
        try:
            packet["terminal_slot_law"] = score_terminal(rows)
        except ValueError as error:
            packet["terminal_slot_law"] = dict(error=str(error))
    fit, rates = envelope(rows, anchors)
    packet.update(clock_origin=origin, anchors=anchors, fit=fit)
    if rates is None:
        return
    for row in rows:
        at = row["absolute_cpu"]
        row["transition_age"] = [at - 2 * row["edge"][1], at - 2 * row["edge"][0]]
    packet["cutoffs"] = cutoffs(rows, rates)
    packet["pairs"], packet["first_excess"] = contrasts(rows, rates)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--check", action="store_true",
                        help="check the fixture, guest result and v15 per-visit terminal prediction")
    args = parser.parse_args()
    try:
        packet = decode(args.input.read_bytes())
        try:
            analyze(packet)
        except ValueError as error:
            packet["fit"] = dict(verified=False, error=str(error))
        print(json.dumps(packet, indent=2))
        if args.check and (packet["flags"] or packet["complete"] != packet["expected"] or
                           any(row["flags"] or not row["stage"] or not row["phase_ok"] for row in packet["rows"]) or
                           packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError("DSR1 continuous-clock scope failed")
        if args.check and packet["version"] == 15:
            law = packet.get("terminal_slot_law", {})
            if not law.get("holdouts"):
                raise ValueError(law.get("error", "Missing DSR1 terminal marker fit"))
            if law["contradictions"]:
                index = law["contradictions"][0]
                row = packet["rows"][index]
                terminal = row["terminal_slots"]
                raise ValueError(f'DSR1 row {index} terminal excess {row["excess"]} disagrees with '
                                 f'{terminal["predicted_excess"]} in RCP slots {terminal["window"]}')
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
