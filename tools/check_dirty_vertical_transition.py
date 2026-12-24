#!/usr/bin/env python3
"""Decode DVT1 fixed-PC prefixes around the programmed VI vertical start."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_dcache_dirty_vertical import MASK, decode_row, intersection
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">208I")
ROW = Struct(">65I")
SUSTAINED_LAYOUTS = {
    296: (Struct(">210I"), Struct(">74I"), 15),
    308: (Struct(">222I"), Struct(">77I"), 16),
}
STARTS = (1023, 37, 196, 198, 200)
ODD_STARTS = (1023, 37, 196, 197, 198)
COMPACT_STARTS = (*STARTS, 197)
COMPACT_PHASE = 1
AGES = (24, 2560)
THIRD_PROFILES = (8, 9)
GAP_PROFILES = (10, 11)
GAPS = (0, 4, 8, 16, 32)
GAP_CUTS = ((248, 0), (248, 32)) + tuple(
    (lines, gap) for lines in (249, 250, 251) for gap in GAPS
)
THIRD_CUTS = (
    (248, 24, 0, 0), (249, 24, 0, 0), (250, 24, 0, 0), (251, 24, 0, 0),
    (250, 12, 0, 0), (250, 18, 0, 0), (250, 30, 0, 0), (250, 36, 0, 0),
    (249, 24, 0, 1), (250, 24, 0, 1), (251, 24, 0, 1), (250, 24, 1, 0),
)


def elapsed(start, end):
    return (end - start) & MASK


def signed(word):
    return (word ^ 0x80000000) - 0x80000000


def survey(words):
    edges = [words[i:i + 3] for i in range(0, len(words), 3)]
    if not any(words):
        return None
    lo, hi, _ = edges[0]
    return dict(edges=edges, ages={line: [elapsed(hi, start), elapsed(lo, end)]
                                  for start, end, line in edges[1:]})


def mode_name(mode, start):
    if mode < 2:
        return ("empty", "passing")[mode]
    return f"start-{start}"


def relationship(row, cadence):
    limit = row["vertical_start"]
    if row["mode"] < 2:
        return mode_name(row["mode"], limit)
    if row["end_beam"] < limit:
        return "before"
    # The odd programmed value has no separate progressive CURRENT
    # readback. The survey still brackets each adjacent even CURRENT.
    edge = cadence and cadence["ages"].get(limit)
    if limit & 1:
        return "after-odd-start"
    if edge and row["close_age"][0] > edge[1]:
        return "after-survey"
    if edge and row["close_age"][1] < edge[0]:
        return "before-survey"
    return "overlap"


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DVT1 header")
    h = HEADER.unpack_from(raw)
    (magic, version, stride, profile, complete, expected, flags, ticks,
     target, victim, origin, code, first_pc, scan_hash) = h[:14]
    if version == 2:
        return decode_sustained(raw)
    if (magic != 0x44565431 or stride != ROW.size or version not in (1, 3)
            or profile not in (0, 2, 3, 4, 5) or (version == 3 and profile)):
        raise ValueError("Invalid DVT1 header")
    if complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid DVT1 packet length")
    valid_counts = (7,) if version == 3 else (160,) if profile >= 4 else (340, 420) if profile else (6, 7)
    if expected not in valid_counts:
        raise ValueError("Invalid DVT1 visit count")
    starts = ODD_STARTS if profile >= 4 else STARTS if profile else COMPACT_STARTS
    clock_origin = h[28] if version == 3 else None
    surveys = ([survey(h[i:i + 18]) for i in range(28, len(h), 18)] if version == 1
               else [None] * 10)
    rows = []
    seen = set()
    for sequence, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        mode, age, slot = values[:3]
        row = decode_row(sequence, values[3:])
        visit = row["visit"]
        if (mode >= len(starts) or age >= len(AGES) or visit not in (0, 1)
                or (profile and slot >= expected // 20)
                or (not profile and (mode not in (0, 1, 3, 5) or age or visit or slot >= 2
                                     or (mode == 5 and (expected != 7 or slot))))):
            raise ValueError("Invalid DVT1 arm")
        key = visit, mode, age, slot
        if key in seen:
            raise ValueError("Duplicate DVT1 arm")
        seen.add(key)
        if not row["flags"] and (row["vertical"] != ((starts[mode] << 16) | 511)
                                 or row["age"] != AGES[age] or row["kind"] != 0
                                 or row["horizontal"] or row["beam"] != 192):
            raise ValueError("Mismatched DVT1 fixture")
        row.update(mode=mode, age_index=age, slot=slot, vertical_start=starts[mode],
                   close_age=[elapsed(row[edge], row["close"]) for edge in ("edge_hi", "edge_lo")])
        if clock_origin is not None:
            phase = row["actual_phase"]
            row["raw_count_phase"] = phase
            if phase is not None:
                row["actual_phase"] = (phase + 2 * (row["open"] < clock_origin) - 2 * (clock_origin % 3)) % 6
        pass_index = visit ^ (profile & 1)
        cadence = surveys[5 * pass_index + mode] if profile else None
        row["first_passing_relation"] = relationship(row, cadence)
        rows.append(row)
    report = dict(sha256=sha256(raw).hexdigest(), profile=profile, expected=expected, complete=complete,
                flags=flags, ticks=ticks, target=target, victim=victim, origin=origin, code=code,
                first_pc=first_pc, scan_hash=scan_hash, vi=h[14:28], surveys=surveys, rows=rows)
    if clock_origin is not None:
        report["clock_origin"] = clock_origin
    return report


def classify(edges, stamp, anchor):
    if not edges or stamp is None:
        return None
    before = anchor
    overlaps = []
    for line, edge in edges.items():
        if stamp[0] > edge[1]:
            before = line
        elif stamp[1] >= edge[0]:
            overlaps.append(line)
    return dict(last_crossed=before, overlapping=overlaps)


def decode_sustained(raw):
    prefix = HEADER.unpack_from(raw)
    layout = SUSTAINED_LAYOUTS.get(prefix[2])
    if not layout or len(raw) < layout[0].size:
        raise ValueError("Invalid sustained DVT1 header")
    header, row_format, edge_count = layout
    h = header.unpack_from(raw)
    (magic, version, stride, profile, complete, expected, flags, ticks,
     target, victim, origin, code, first_pc, scan_hash) = h[:14]
    third = profile in THIRD_PROFILES
    spacing = profile in GAP_PROFILES
    visits = 8 * len(GAP_CUTS) if spacing else 4 * len(THIRD_CUTS) if third else 160
    if ((magic, version, expected) != (0x44565431, 2, visits)
            or profile not in (6, 7, *THIRD_PROFILES, *GAP_PROFILES) or complete > expected
            or len(raw) != header.size + complete * stride):
        raise ValueError("Invalid sustained DVT1 header or length")
    clock, clock_valid = h[28:30]
    step = 3 * edge_count
    words = [h[i:i + step] for i in range(30, len(h), step)]
    surveys = [survey(chunk) for i, chunk in enumerate(words) if not spacing or i % 2 == 0]
    refresh = []
    if spacing:
        for chunk in words[1::2]:
            anchor = chunk[:3]
            refresh.append(dict(anchor=anchor, changes=[
                dict(count=[lo, hi], value=value,
                     aperture=[elapsed(anchor[1], lo), elapsed(anchor[0], hi)])
                for lo, hi, value in zip(chunk[3::3], chunk[4::3], chunk[5::3], strict=True) if value
            ]))
    rows = []
    seen = set()
    for sequence, values in enumerate(row_format.iter_unpack(raw[header.size:])):
        mode, age, slot = values[:3]
        row = decode_row(sequence, values[3:65])
        bank_edge, bank_end = values[65:68], values[68:71]
        sync_open, terminal = values[71:73]
        next_beam, half = values[73:-1], values[-1]
        visit = row["visit"]
        cuts = len(GAP_CUTS) if spacing else len(THIRD_CUTS) if third else 10
        if (mode > int(not spacing) or age > 1 or slot >= cuts
                or visit > 1 or terminal > 1 or half > 1):
            raise ValueError("Invalid sustained DVT1 arm")
        if third and not row["flags"] and (row["prefix"], row["age"], mode, terminal) != THIRD_CUTS[slot]:
            raise ValueError("Mismatched DVT1 third-edge cut")
        if spacing and not row["flags"] and (row["prefix"], row["arm"] - 1, row["age"]) != (*GAP_CUTS[slot], 24):
            raise ValueError("Mismatched DVT1 terminal spacing")
        key = visit, mode, slot, half, terminal
        if key in seen:
            raise ValueError("Duplicate sustained DVT1 arm")
        seen.add(key)
        cadence = surveys[visit if spacing else 2 * visit + mode]

        def bracket(lo, hi):
            return [elapsed(row["edge_hi"], lo), elapsed(row["edge_lo"], hi)]

        phase = row["actual_phase"]
        if phase is not None:
            phase = (phase + 2 * (row["open"] < clock) - 2 * (clock % 3)) % 6
        last = bracket(row["last_open"], row["last_close"]) if terminal else None
        close = bracket(row["close"], row["close"])
        drain = bracket(sync_open, row["sync"])
        edges = cadence["ages"] if cadence else {}
        if cadence and next_beam and next_beam[2]:
            lo, hi = bracket(*next_beam[:2])
            span_lo, span_hi = edges[cadence["edges"][-1][2]]
            n = len(cadence["edges"]) - 1
            edges = {}
            for line in range(row["beam"] + 2, next_beam[2] + 1, 2):
                steps = (next_beam[2] - line) // 2
                edges[line] = [lo - (steps * span_hi + n - 1) // n, hi - steps * span_lo // n]
        row.update(mode=mode, age_index=age, slot=slot, half=half, terminal=terminal,
                   relative_phase=phase, bank_edge=bank_edge, bank_end=bank_end, sync_open=sync_open,
                   bank_age=[elapsed(t, row["open"]) for t in (bank_edge[1], bank_edge[0])] if bank_edge[2] else None,
                   last_alloc_age=last, close_age=close, sync_age=drain, next_beam=next_beam, visit_edges=edges,
                   last_alloc_phase=classify(edges, last, row["beam"]), close_phase=classify(edges, close, row["beam"]),
                   sync_phase=classify(edges, drain, row["beam"]),
                   launch_end_scanlines=(row["end_beam"] - row["beam"]) // 2)
        if spacing:
            row["gap"] = GAP_CUTS[slot][1]
        rows.append(row)
    report = dict(sha256=sha256(raw).hexdigest(), profile=profile, expected=expected, complete=complete,
                flags=flags, ticks=ticks, target=target, victim=victim, origin=origin, code=code,
                first_pc=first_pc, scan_hash=scan_hash, vi=h[14:28], surveys=surveys, rows=rows,
                clock_origin=clock, clock_valid=clock_valid)
    if spacing:
        report["refresh_surveys"] = refresh
    return report


def sustained_opening(rows):
    lo = max(r["aperture"][0] for r in rows)
    hi = min(r["aperture"][1] for r in rows)
    phases = {r["relative_phase"] for r in rows}
    return [lo, hi] if lo <= hi and len(phases) == 1 and None not in phases else None


def sustained_comparisons(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        groups[row["visit"], row["slot"], row["half"]][row["mode"], row["terminal"]] = row
    matched = []
    for (visit, slot, half), arms in sorted(groups.items()):
        if len(arms) != 4:
            continue
        empty, empty_terminal, passing, passing_terminal = (arms[m, t] for m in range(2) for t in range(2))
        matched.append(dict(visit=visit, slot=slot, half=half, lines=empty["prefix"], age=empty["age"],
                            aperture=sustained_opening(arms.values()),
                            absolute=[empty["issue"], passing["issue"]],
                            issue_delta=passing["issue"] - empty["issue"],
                            sync_delta=(elapsed(passing["close"], passing["sync"]) -
                                        elapsed(empty["close"], empty["sync"])),
                            terminal_offsets=[empty_terminal["issue"] - empty["issue"],
                                              passing_terminal["issue"] - passing["issue"]],
                            lines_crossed=[empty["launch_end_scanlines"], passing["launch_end_scanlines"]]))
    increments = []
    for (visit, slot, half), arms in sorted(groups.items()):
        if slot not in (1, 2, 4, 5) or len(arms) != 4:
            continue
        prior = groups.get((visit, slot - 1, half), {})
        if len(prior) != 4:
            continue
        empty, passing = (arms[mode, 0]["issue"] - prior[mode, 0]["issue"] for mode in range(2))
        increments.append(dict(visit=visit, slot=slot, half=half,
                               aperture=sustained_opening([*arms.values(), *prior.values()]),
                               absolute=[empty, passing], issue_delta=passing - empty))
    return matched, increments


def third_edge_comparisons(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        groups[row["visit"], row["half"]][row["slot"]] = row
    observations = []
    increments = []
    shifts = []
    for (visit, half), arms in sorted(groups.items()):
        for first, second in ((0, 1), (1, 2), (2, 3), (1, 8), (2, 9), (3, 10), (2, 11)):
            if first not in arms or second not in arms:
                continue
            a, b = arms[first], arms[second]
            item = dict(visit=visit, half=half, slots=[first, second], lines=[a["prefix"], b["prefix"]],
                        aperture=sustained_opening((a, b)), issue_delta=b["issue"] - a["issue"])
            (increments if second < 4 else observations).append(item)
        for slot in range(4, 8):
            if 2 in arms and slot in arms:
                a, b = arms[2], arms[slot]
                shifts.append(dict(visit=visit, half=half, gate=b["age"], apertures=[a["aperture"], b["aperture"]],
                                   aperture_overlap=sustained_opening((a, b)),
                                   issue_delta=b["issue"] - a["issue"], placement=b["close_phase"]))
    return observations, increments, shifts


def gap_comparisons(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        groups[row["visit"], row["half"], row["prefix"], row["gap"]][row["terminal"]] = row

    pairs, increments, shifts = [], [], []
    for (visit, half, lines, gap), arms in sorted(groups.items()):
        if set(arms) != {0, 1}:
            continue
        plain, witness = arms[0], arms[1]
        label = dict(visit=visit, half=half, lines=lines, gap=gap)
        pairs.append(label | dict(aperture=sustained_opening(arms.values()),
                                  issue=[plain["issue"], witness["issue"]],
                                  close=[plain["close_age"], witness["close_age"]],
                                  last_sw=witness["last"], last_alloc=witness["last_alloc_age"],
                                  phase=witness["relative_phase"]))
        before = groups.get((visit, half, lines - 1, gap), {})
        if 0 in before:
            increments.append(label | dict(aperture=sustained_opening((before[0], plain)),
                                           issue_delta=plain["issue"] - before[0]["issue"]))
        base = groups.get((visit, half, lines, 0), {})
        if gap and set(base) == {0, 1}:
            shifts.append(label | dict(aperture=sustained_opening((*arms.values(), *base.values())),
                                       issue_delta=plain["issue"] - base[0]["issue"],
                                       issue_minus_gap=plain["issue"] - base[0]["issue"] - gap,
                                       last_open_delta=(elapsed(witness["open"], witness["last_open"]) -
                                                        elapsed(base[1]["open"], base[1]["last_open"])),
                                       last_sw_delta=witness["last"] - base[1]["last"],
                                       before_bank=[row["bank_edge"][2] for row in (*base.values(), *arms.values())]))
    return pairs, increments, shifts


def comparisons(report):
    if report["profile"] in THIRD_PROFILES:
        matched, increments, _ = third_edge_comparisons(report)
        return matched, increments
    if report["profile"] in GAP_PROFILES:
        pairs, increments, _ = gap_comparisons(report)
        return pairs, increments
    if report["profile"] in (6, 7):
        return sustained_comparisons(report)
    groups = defaultdict(dict)
    for row in report["rows"]:
        if not row["flags"]:
            groups[row["visit"], row["age_index"], row["prefix"]][row["mode"]] = row
    matched = []
    increments = []
    previous = {}
    for (visit, age, prefix), arms in sorted(groups.items()):
        if 0 not in arms:
            continue
        for mode, row in sorted(arms.items()):
            if mode == 0:
                continue
            empty = arms[0]
            aperture = intersection([empty, row])
            name = mode_name(mode, row["vertical_start"])
            item = dict(visit=visit, age=AGES[age], lines=prefix, mode=name,
                        aperture=aperture, phase=row["actual_phase"],
                        issue_delta=row["issue"] - empty["issue"],
                        drain_delta=row["drain"] - empty["drain"],
                        beam=[empty["end_beam"], row["end_beam"]],
                        close_age=row["close_age"], relation=row["first_passing_relation"])
            matched.append(item)
            key = visit, age, mode
            if key in previous:
                old_empty, old = previous[key]
                bounds = intersection([old_empty, old, empty, row])
                increments.append(dict(visit=visit, age=AGES[age], mode=name,
                                       lines=[old["prefix"], prefix], aperture=bounds,
                                       relations=[old["first_passing_relation"], item["relation"]],
                                       beam=[old["end_beam"], row["end_beam"]],
                                       issue_delta=item["issue_delta"] - (old["issue"] - old_empty["issue"])))
            previous[key] = empty, row
    return matched, increments


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(row["flags"] or row["actual_phase"] is None for row in report["rows"])
            or any(row["aperture"] is None for row in report["comparisons"])):
        raise ValueError("Incomplete or failing DVT1 sample")
    if "clock_origin" in report and not report["profile"] and any(
            row["actual_phase"] != COMPACT_PHASE for row in report["rows"]):
        raise ValueError("Incorrect compact DVT1 opening phase")
    if report["profile"] in (6, 7, *THIRD_PROFILES, *GAP_PROFILES):
        first, last = (192, 222) if report["rows"][0]["next_beam"] else (194, 222)
    else:
        first, last = 194, 204
    if report["profile"] and any(not x or list(x["ages"]) != list(range(first, last, 2))
                                 for x in report["surveys"]):
        raise ValueError("Incomplete DVT1 line surveys")
    if "mailbox" in report:
        info = report["mailbox"]
        kind, value, lo, hi = info["result"]
        if (info["id"], info["parameter"]) != (2455 if report["profile"] else 2527, report["profile"]):
            raise ValueError("Incorrect DVT1 selection")
        if not ((kind == 1 and value == lo == hi == 0)
                or (kind == 8 and signed(lo) <= signed(value) <= signed(hi))):
            raise ValueError("Failing DVT1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = None
        if raw.startswith(MAILBOX_MAGIC):
            info, raw = decode_mailbox(raw)
        report = decode(raw)
        if info is not None:
            report["mailbox"] = info
        if report["profile"] in THIRD_PROFILES:
            report["comparisons"], report["increments"], report["launch_shifts"] = third_edge_comparisons(report)
        elif report["profile"] in GAP_PROFILES:
            report["comparisons"], report["increments"], report["gap_shifts"] = gap_comparisons(report)
        else:
            report["comparisons"], report["increments"] = comparisons(report)
        if args.check:
            check(report)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
