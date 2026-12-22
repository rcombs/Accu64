#!/usr/bin/env python3
"""Verify the first cached store at a phase-matched, shifted VI window."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects
else:
    from check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects

GATES = {"closed": 0, "earlier": 0x002c02ac, "nominal": 0x006c02ec, "later": 0x00ac032c}
DELAYS = (152, 192, 232, 272, 312, 352, 392, 432, 472, 512, 592, 672, 832, 992, 1312, 1632, 2272)
CASES = tuple(product(range(2), GATES, STATES, DELAYS))
OVERLONG_GATES = {"closed": 0, "inside": 0x00ac0305, "outside": 0x00ac0306, "overlong": 0x00ac032c}
COMPACT_GATES = {name: gate for name, gate in OVERLONG_GATES.items() if name != "outside"}
COMPACT_PAIR = {name: OVERLONG_GATES[name] for name in ("closed", "overlong")}
OVERLONG_DELAYS = (152, 232, 312, 392, 472, 592, 672, 832, 952, 992, 1032, 1312)
LATE_SWEEP = tuple(range(984, 1013, 4))
DENSE_DELAYS = (*OVERLONG_DELAYS[:9], *LATE_SWEEP, *OVERLONG_DELAYS[-2:])
FINE_LATE_SWEEP = (*LATE_SWEEP[:5], *range(1004, 1013))
FINE_DELAYS = (*OVERLONG_DELAYS[:9], *FINE_LATE_SWEEP, *OVERLONG_DELAYS[-2:])
TIGHT_LATE_SWEEP = (984, *range(988, 1013))
TIGHT_DELAYS = (*OVERLONG_DELAYS[:9], *TIGHT_LATE_SWEEP, *OVERLONG_DELAYS[-2:])
LOW_BANK_CUTS = {b"OHS7": {1004: 1008, 1008: 1004}, b"OHS8": {1006: 1008, 1008: 1006}}
ONSET_LINES = (36, 38, 40)
ONSET_DELAYS = (232, 472, 832, 992)
COMPACT_FIXED = ((384, "clean", 1005), (440, "dirty", 472), (496, "warm", 232))
COMPACT_CUTS = ((384, "clean", 992), (440, "dirty", 472), (496, "warm", 232))
COMPACT_PHASES = ((344, "clean", 984), *COMPACT_CUTS)
COMPACT_SWEEP = ((256, "clean", 984), (280, "clean", 988), (304, "clean", 996), (328, "clean", 1000),
                 (352, "clean", 1004), (384, "clean", 992), (412, "clean", 1008), (440, "dirty", 472),
                 (468, "clean", 1012), (496, "warm", 232))
COMPACT_SHOULDERS = ((256, "clean", 984), (280, "clean", 988), (304, "clean", 984), (328, "clean", 1000),
                     (352, "clean", 984), (384, "clean", 992), (412, "clean", 984), (440, "dirty", 472),
                     (468, "clean", 1012), (496, "warm", 232))
COMPACT_COMPARE = ((256, "clean", 998), (280, "clean", 1002), (304, "clean", 996), (328, "clean", 1008),
                   (352, "clean", 1004), (384, "clean", 1008), (412, "clean", 998), (440, "dirty", 472),
                   (468, "clean", 1016), (496, "warm", 232))
LAYOUTS = {
    b"ZFS1": (GATES, DELAYS, struct.Struct(">23I")),
    b"OHS1": (OVERLONG_GATES, OVERLONG_DELAYS, struct.Struct(">29I")),
    b"OHS2": (OVERLONG_GATES, OVERLONG_DELAYS, struct.Struct(">29I")),
    b"OHS3": (OVERLONG_GATES, OVERLONG_DELAYS, struct.Struct(">33I")),
    b"OHS4": (OVERLONG_GATES, OVERLONG_DELAYS, struct.Struct(">33I")),
    b"OHS5": (OVERLONG_GATES, DENSE_DELAYS, struct.Struct(">33I")),
    b"OHS6": (OVERLONG_GATES, DENSE_DELAYS, struct.Struct(">33I")),
    b"OHS7": (OVERLONG_GATES, DENSE_DELAYS, struct.Struct(">33I")),
    b"OHS8": (OVERLONG_GATES, FINE_DELAYS, struct.Struct(">33I")),
    b"OHS9": (OVERLONG_GATES, FINE_DELAYS, struct.Struct(">33I")),
    b"OHSA": (OVERLONG_GATES, FINE_DELAYS, struct.Struct(">33I")),
    b"OHSB": (OVERLONG_GATES, TIGHT_DELAYS, struct.Struct(">33I")),
    b"OHSC": (OVERLONG_GATES, TIGHT_DELAYS, struct.Struct(">33I")),
    b"OHSD": (OVERLONG_GATES, TIGHT_DELAYS, struct.Struct(">33I")),
    b"OHC2": (OVERLONG_GATES, (), struct.Struct(">33I")),
    b"OHC3": (OVERLONG_GATES, (), struct.Struct(">33I")),
    b"OHC4": (OVERLONG_GATES, (), struct.Struct(">33I")),
    b"OHC5": (COMPACT_GATES, (), struct.Struct(">33I")),
    b"OHC6": (COMPACT_GATES, (), struct.Struct(">33I")),
    b"OHC7": (COMPACT_PAIR, (), struct.Struct(">33I")),
    b"OHC8": (COMPACT_PAIR, (), struct.Struct(">33I")),
    b"OHC9": (COMPACT_PAIR, (), struct.Struct(">33I")),
    b"OHCA": (COMPACT_PAIR, (), struct.Struct(">33I")),
    b"OHCB": (COMPACT_PAIR, (), struct.Struct(">33I")),
}
QUIET = (24, 25)
OVERLONG_QUIET = (23, 24)


def decode(raw):
    if raw[:4] not in LAYOUTS:
        raise ValueError("Invalid first-store packet magic")
    gates, delays, record = LAYOUTS[raw[:4]]
    onset = raw[:4] in (b"OHS2", b"OHS3", b"OHS4", b"OHS5", b"OHS6", b"OHS9", b"OHSA", b"OHSB", b"OHSC", b"OHSD", *LOW_BANK_CUTS)
    compact = raw[:3] == b"OHC"
    reset = raw[:4] in (b"OHS3", b"OHS4", b"OHS5", b"OHS6", b"OHS9", b"OHSA", b"OHSB", b"OHSC", b"OHSD", *LOW_BANK_CUTS) or compact
    if raw[:4] in (b"OHCA", b"OHCB"):
        cuts = COMPACT_FIXED
    elif raw[:4] == b"OHC9":
        cuts = COMPACT_COMPARE
    elif raw[:4] == b"OHC8":
        cuts = COMPACT_SHOULDERS
    elif raw[:4] in (b"OHC6", b"OHC7"):
        cuts = COMPACT_SWEEP
    elif raw[:4] in (b"OHC4", b"OHC5"):
        cuts = COMPACT_PHASES
    else:
        cuts = COMPACT_CUTS
    if compact:
        arms = tuple((line, gate, state, age)
                     for gate, (line, state, age) in product(gates, cuts))
    else:
        arms = tuple(product((384,), gates, STATES, delays))
    if onset:
        arms += tuple(product(ONSET_LINES, gates, STATES, ONSET_DELAYS))
    cases = [(visit, *arm) for visit, arm in product(range(2), arms)]
    if len(raw) != HEADER.size + len(cases) * record.size:
        raise ValueError("Invalid first-store packet magic or size")
    _, version, ready, failed, tv, complete, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, complete, line) != (1, 1, 0, 1, len(cases), 384)
            or not target or not alias or target == alias or (target | alias) & 8191
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10]) !=
            (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failures = [(case, words[0]) for case, words in zip(
                    cases, record.iter_unpack(raw[HEADER.size:]), strict=True) if words[0]]
        raise ValueError(f"First-store setup or guards {failed:#x}, {complete}/{len(cases)} arms, {failures[:5]}")
    if gates != GATES and vi[12:14] != [512, 1024]:
        raise ValueError("Overlong gate scale changed")

    rows = []
    for (visit, sample_line, gate, state, delay), words in zip(
            cases, record.iter_unpack(raw[HEADER.size:]), strict=True):
        actual_delay = delay
        if (raw[:4] in LOW_BANK_CUTS and sample_line == 384 and gate == "overlong" and state == "clean"
                and not words[24] & 0x10000):
            actual_delay = LOW_BANK_CUTS[raw[:4]].get(delay, delay)
        row = decode_row(words[:22], visit, gate, state, actual_delay, gates[gate], line=sample_line)
        row["nominal_delay"] = delay
        if (raw[:4] in (b"OHCA", b"OHCB", b"OHC9", b"OHS6", b"OHS9", b"OHSA", b"OHSB", b"OHSC", b"OHSD", *LOW_BANK_CUTS)
                and elapsed(row["edge"][1], row["edge"][0]) > 16):
            raise ValueError(f"{visit}/{gate}/{sample_line}: invalid VI compare bracket")
        if raw[:4] in (b"OHCB", b"OHSD") and (sample_line, state, delay) == (384, "clean", 1005):
            low, high = row["opening"]
            if high - low != 1 or not 1009 <= low < high <= 1011:
                raise ValueError(f"{visit}/{gate}/{sample_line}: invalid precise compare opening")
        first_stamp, start = words[22], row["count"][0]
        first = elapsed(first_stamp, start)
        if words[7] != (sample_line if onset or compact else 0) or not 0 < first < row["first_eight"]:
            raise ValueError(f"{visit}/{gate}/{state}/{delay}: invalid first-store stamp")
        row.update(first_store=first, first_store_stamp=first_stamp,
                   first_store_from_edge=[age + first for age in row["opening"]])
        if gates != GATES:
            before, after = words[23:26], words[26:29]
            if (not before[1] & 0x20000 or (before[1] ^ after[1]) & ~0x10000
                    or not 0 < elapsed(before[2], before[0]) < 256
                    or not 0 < elapsed(after[2], after[0]) < 256
                    or elapsed(start, before[2]) >= 2_000_000
                    or elapsed(after[0], row["count"][-1]) >= 2_000_000):
                raise ValueError(f"{visit}/{gate}/{state}/{delay}: invalid RI snapshot")
            row.update(ri_before=before, ri_after=after, line=sample_line)
        if reset:
            cleared, restored, clear_beam, restore_beam = words[29:33]
            if not compact or sample_line == cuts[0][0]:
                if clear_beam & 0x3fe != 514 or not 6000 <= elapsed(restored, cleared) < 12000:
                    raise ValueError(f"{visit}/{gate}/{sample_line}: invalid pixel-type reset")
                row["gate_reset"] = dict(count=[cleared, restored], beam=[clear_beam, restore_beam])
            elif any(words[29:33]):
                raise ValueError(f"{visit}/{gate}/{sample_line}: gate reset within a continuous field")
        if compact and sample_line != cuts[0][0]:
            interval = elapsed(row["edge"][1], rows[-1]["edge"][1])
            distance = sample_line - rows[-1]["line"]
            if not 1320 * distance <= interval <= 1660 * distance:
                raise ValueError(f"{visit}/{gate}/{sample_line}: compact visits did not share a field")
        rows.append(row)
    return dict(magic=raw[:4].decode(), sha256=sha256(raw).hexdigest(), target=target, alias=alias, origin=origin, vi=vi,
                gates=gates, rows=rows, complete=len(rows), flags=failed)


def visits(report, line=384, *, nominal=False):
    groups = defaultdict(list)
    for row in report["rows"]:
        if row.get("line", 384) == line:
            age = row["nominal_delay"] if nominal else row["deadline"]
            groups[row["mode"], row["state"], age].append(row)
    return groups


def pairs(samples, controls):
    return [dict(visits=[a["visit"], b["visit"]], openings=[a["opening"], b["opening"]],
                 first_store=a["first_store"] - b["first_store"])
            for a, b in product(samples, controls) if intersects(a["opening"], b["opening"])]


def contrasts(report):
    measurements = {}
    gates = report.get("gates", GATES)
    anchor = "nominal" if gates == GATES else "inside"
    for line in sorted({row.get("line", 384) for row in report["rows"]}):
        groups = visits(report, line)
        cohorts = sorted({(state, age) for _, state, age in groups})
        label = "" if line == 384 else f"line-{line}/"
        for mode, (state, phase) in product(tuple(gates)[1:], cohorts):
            controls = ("closed",) if mode == anchor or anchor not in gates else ("closed", anchor)
            if mode == "overlong" and "outside" in gates:
                controls += ("outside",)
            for control in controls:
                measurements[f"{label}{mode}-minus-{control}/{state}/{phase}"] = pairs(
                    groups[mode, state, phase], groups[control, state, phase])
        for mode, phase in product(gates, sorted({age for _, age in cohorts})):
            if (mode, "dirty", phase) in groups and (mode, "clean", phase) in groups:
                measurements[f"{label}{mode}/dirty-minus-clean/{phase}"] = pairs(
                    groups[mode, "dirty", phase], groups[mode, "clean", phase])
    return measurements


def distribution(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        line = row.get("line", 384)
        prefix = "" if line == 384 else f"line-{line}/"
        groups[f"{prefix}{row['mode']}/{row['state']}"].append(row["first_store"])
    return {case: dict(range=[min(values), max(values)],
                       delayed=sum(v > QUIET[1] for v in values),
                       samples=len(values))
            for case, values in groups.items()}


def timing_issues(report, refs):
    if report.get("gates", GATES) != GATES:
        issues = []
        for row in report["rows"]:
            if row["state"] == "warm":
                low, high = 1, 1
            elif row["mode"] == "closed" or ("gate_reset" in report["rows"][0] and row["line"] == 36):
                low, high = OVERLONG_QUIET
            else:
                continue
            if not low <= row["first_store"] <= high:
                issues.append(f"{row['visit']}/{row['mode']}/{row['state']}/{row['deadline']}: "
                              f"{row['first_store']} Count outside {low}…{high}")
        if "gate_reset" in report["rows"][0]:
            magic = report.get("magic")
            if magic in ("OHCA", "OHCB"):
                (line, state, age), *_ = COMPACT_FIXED
                group = visits(report, line)
                controls = {r["visit"]: r for r in group["closed", state, age]}
                for sample in group["overlong", state, age]:
                    visit = sample["visit"]
                    control = controls[visit]
                    if not intersects(sample["opening"], control["opening"]):
                        issues.append(f"Line {line} +{age}, visit {visit}: no matched openings")
                        continue
                    delta = sample["first_store"] - control["first_store"]
                    if not 16 <= delta <= 32:
                        issues.append(f"Line {line} +{age}, visit {visit}: {delta:+} Count outside +16…+32")
                return issues
            if magic in ("OHS6", "OHS7", "OHS8", "OHS9", "OHSA", "OHSB", "OHSC", "OHSD"):
                sweep = {"OHS8": FINE_LATE_SWEEP, "OHS9": FINE_LATE_SWEEP,
                         "OHSA": FINE_LATE_SWEEP, "OHSB": TIGHT_LATE_SWEEP,
                         "OHSC": TIGHT_LATE_SWEEP, "OHSD": TIGHT_LATE_SWEEP}.get(magic, LATE_SWEEP)
                busy_cut = {"OHS9": 1005, "OHSA": 996, "OHSB": 996, "OHSC": 1005, "OHSD": 1005}.get(magic, 1008)
                cuts = [(384, age, 16 if age == busy_cut else -24, 32) for age in sweep]
                cuts += [(38, 992, -1, 1), (40, 992, -1, 1)]
                for line, age, low, high in cuts:
                    groups = visits(report, line, nominal=True)
                    for sample in groups["overlong", "clean", age]:
                        visit = sample["visit"]
                        controls = groups["closed", "clean", sample["deadline"]]
                        control = next(row for row in controls if row["visit"] == visit)
                        if not intersects(sample["opening"], control["opening"]):
                            issues.append(f"Line {line} +{age}, visit {visit}: no matched openings")
                            continue
                        delta = sample["first_store"] - control["first_store"]
                        if not low <= delta <= high:
                            issues.append(f"Line {line} +{age}, visit {visit}: {delta:+} Count "
                                          f"outside {low:+}…{high:+}")
                return issues
            # Earlier captures retain the original ROM's timing interpretation.
            sweep = {"OHC8": COMPACT_SHOULDERS, "OHC9": COMPACT_COMPARE}.get(magic, COMPACT_SWEEP)
            compact_cuts = [cut for cut in sweep if cut[1] == "clean" and cut[0] != 384]
            compact_cuts.append(COMPACT_PHASES[0])
            settled_age = next(age for line, _, age in sweep if line == 384)
            for line, age, low, high in ((384, settled_age, 16, 27), (38, 992, -1, 1), (40, 992, -1, 1)):
                groups = visits(report, line)
                if not groups:
                    continue
                dense = line == 384 and ("overlong", "clean", 984) in groups
                phases = LATE_SWEEP if dense else (age,)
                label = "clean late sweep" if dense else f"clean +{age}"
                matched = [pairs(groups["overlong", "clean", phase], groups["closed", "clean", phase])
                           for phase in phases]
                maximum = max(row["first_store"] for phase in matched for row in phase) if all(matched) else None
                if line == 384:
                    if dense or report["gates"] == COMPACT_PAIR:
                        high = 32
                    for extra_line, state, cutoff in compact_cuts:
                        extra = visits(report, extra_line)
                        if not extra:
                            continue
                        label = "compact clean sweep"
                        extra_pairs = pairs(extra["overlong", state, cutoff], extra["closed", state, cutoff])
                        if not extra_pairs:
                            issues.append(f"Line {extra_line}: no matched compact +{cutoff} openings")
                        elif maximum is not None:
                            maximum = max(maximum, *(row["first_store"] for row in extra_pairs))
                if maximum is None:
                    issues.append(f"Line {line}: no matched {label} openings")
                elif not low <= maximum <= high:
                    issues.append(f"Line {line}: overlong minus closed {label} "
                                  f"{maximum:+} Count outside {low:+}…{high:+}")
        return issues
    problems = []
    ranges = distribution(report)
    physical = [distribution(ref) for ref in refs]
    for mode, state in product(GATES, STATES):
        key = f"{mode}/{state}"
        lo, hi = ranges[key]["range"]
        if state == "warm" or mode == "closed":
            low, high = (1, 1) if state == "warm" else QUIET
            if lo < low or hi > high:
                problems.append(f"{key}: control range {lo}…{hi} outside {low}…{high}")
            continue
        if lo > QUIET[1] or not ranges[key]["delayed"]:
            problems.append(f"{key}: expected both ordinary and delayed first stores")
        if physical:
            low = min(ref[key]["range"][0] for ref in physical)
            high = max(ref[key]["range"][1] for ref in physical)
            if lo < low or hi > high:
                problems.append(f"{key}: observed range {lo}…{hi} outside cold envelope {low}…{high}")

    groups = visits(report)
    for mode, state in product(("earlier", "nominal", "later"), ("clean", "dirty")):
        matched_tail = any(a["first_store"] > QUIET[1]
                           and a["first_store"] > b["first_store"]
                           and intersects(a["opening"], b["opening"])
                           for phase in DELAYS
                           for a, b in product(groups[mode, state, phase], groups["closed", state, phase]))
        if not matched_tail:
            problems.append(f"{mode}/{state}: no delayed store at an overlapping closed opening")
    return problems


def comparison(report, references):
    output = {}
    for ref in references:
        if any(ref[key] != report[key] for key in ("target", "alias", "origin", "gates")):
            raise ValueError("Reference packets must have the same physical layout and gates")
        result = output[ref["sha256"]] = {}
        for line in sorted({row.get("line", 384) for row in report["rows"]}):
            reference_groups = visits(ref, line)
            groups = visits(report, line)
            if groups.keys() != reference_groups.keys():
                raise ValueError(f"Reference packets must have the same cohorts for halfline {line}")
            label = "" if line == 384 else f"line-{line}/"
            for (mode, state, phase), rows in groups.items():
                result[f"{label}{mode}/{state}/{phase}"] = pairs(rows, reference_groups[mode, state, phase])
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires at least two cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        refs = [decode(path.read_bytes()) for path in args.reference]
        if len({ref["sha256"] for ref in refs}) != len(refs):
            raise ValueError("Cold reference packets must be distinct")
        for ref in refs:
            issues = timing_issues(ref, [])
            if issues:
                raise ValueError(f"Cold reference {ref['sha256'][:12]} failed timing checks: {issues}")
        report["distribution"] = distribution(report)
        report["phase_contrasts"] = contrasts(report)
        report["reference_comparison"] = comparison(report, refs)
        report["timing_issues"] = timing_issues(report, refs)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        for label, span in report["distribution"].items():
            low, high = span["range"]
            print(f"{label}: {low}…{high} Count, {span['delayed']}/{span['samples']} above 25")
        for issue in report["timing_issues"]:
            print(issue)
        print(f"{len(report['rows'])} arms verified, {len(report['timing_issues'])} timing differences")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return bool(args.check_timing and report["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
