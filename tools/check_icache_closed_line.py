#!/usr/bin/env python3
"""Decode ICL1 and compare reciprocal, phase-matched refill intervals."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_icache_demand_locality import DEVICES, elapsed, intersection

ID = 2414
HEADER = struct.Struct(">172I")
ROW = struct.Struct(">35I")
PHASE_STAMP = struct.Struct(">2I")
SINGLE_STAMP = struct.Struct(">5I")
MODES = ("empty", "passing")
PLACEMENTS = ("near_24000", "far_80000")
PHASES = ("before", "edge_before", "edge_after", "after", "late", "late_24",
          "crossing_16", "noncrossing_16")
SWEEP_AGES = tuple(range(2900, 2979, 6))
SWEEP_PHASES = tuple(f"age_{age}" for age in SWEEP_AGES) + ("late",)
NEAR_AGES = tuple(range(2512, 2561, 8))
NEAR_GATES = tuple(f"age_{age}_16" for age in NEAR_AGES) + ("prefix_7", "prefix_8", "noncrossing_16")
NEAR_PHASES = tuple(f"{gate}_phase_{phase}" for phase in range(6) for gate in NEAR_GATES)
SINGLE_AGES = SWEEP_AGES[1:7]
SINGLE_PHASES = tuple(f"age_{age}" for age in SINGLE_AGES) + ("late",)
SINGLE_ARMS = ("hot_hot", "cold_hot", "hot_cold", "cold_cold", "aliased_hot_a", "aliased_hot_b",
               "delayed_hot_cold", "delayed_aliased_hot_a")
SINGLE_ALIASES = {"aliased_hot_a", "aliased_hot_b", "delayed_aliased_hot_a"}
SINGLE_DELAY = 25
BASELINE = {"crossing_16": "noncrossing_16", "noncrossing_16": "noncrossing_16"}
ROWS = 2 * len(MODES) * len(PLACEMENTS) * len(PHASES) * 2
SWEEP_ROWS = 2 * len(MODES) * len(SWEEP_PHASES) * 2
NEAR_ROWS = 2 * len(MODES) * len(NEAR_PHASES) * 2
SINGLE_ROWS = 2 * len(MODES) * len(SINGLE_PHASES) * len(SINGLE_ARMS)
PROFILES = {1: (PHASES, ROWS), 2: (SWEEP_PHASES, SWEEP_ROWS), 3: (NEAR_PHASES, NEAR_ROWS),
            4: (SINGLE_PHASES, SINGLE_ROWS)}
KEY = ("visit", "placement", "phase")


def relative(origin, count):
    return elapsed(origin - 0x80000000, count) - 0x80000000


def edge_ages(stamp, anchor, edge, next_edge, anchor_line, line):
    _, _, lo, hi = edge
    if edge[1] == line:
        return [relative(hi, stamp), relative(lo, stamp)], "observed"
    if anchor_line != line - 2 or next_edge[1] != line + 2:
        return None, None
    # Neighboring steady NTSC lines bracket the intervening edge by their
    # midpoint, allowing a Count tick in either direction for rounding.
    before_lo, before_hi = (relative(stamp, v) for v in anchor)
    next_lo, next_hi = (relative(stamp, v) for v in next_edge[2:])
    return [-((before_hi + next_hi + 1) // 2 + 1),
            -((before_lo + next_lo) // 2 - 1)], "interpolated"


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated ICL1 header")
    (magic, version, count, flags, stride, runner, opening, pair, close, scan,
     tv, modes, *states) = HEADER.unpack_from(raw)
    if magic != 0x49434c31 or version not in PROFILES or stride != ROW.size or modes != len(MODES):
        raise ValueError("Invalid ICL1 header")
    phases, expected = PROFILES[version]
    row_end = HEADER.size + count * ROW.size
    stamp = {3: PHASE_STAMP, 4: SINGLE_STAMP}.get(version)
    tail_bytes = 4 + count * stamp.size if stamp else 0
    if count > expected or len(raw) != row_end + tail_bytes:
        raise ValueError("Invalid ICL1 packet size")
    origin = struct.unpack_from(">I", raw, row_end)[0] if stamp else None
    rows = []
    slot_keys = set()
    for index, values in enumerate(ROW.iter_unpack(raw[HEADER.size:row_end])):
        (visit, mode, placement, phase, collide, line, a, b, failed,
         previous, lo, hi, beam, start, end, after, after_count, ret_a, ret_b,
         age, anchor_line, gate_lo, gate_hi, tag_a, tag_b,
         *witnesses) = values
        if (visit > 1 or mode >= len(MODES) or placement >= len(PLACEMENTS)
                or phase >= len(phases) or collide > 1):
            raise ValueError("Invalid ICL1 visit metadata")
        if version == 2 and not failed:
            programmed = (line - 2, SWEEP_AGES[phase]) if phase < len(SWEEP_AGES) else (line, 768)
            if placement != 1 or (anchor_line, age) != programmed:
                raise ValueError("Invalid ICL1 far sweep schedule")
        stamps = stamp.unpack_from(raw, row_end + 4 + index * stamp.size) if stamp else ()
        arm = collide
        if version == 4:
            arm = stamps[4]
            if arm >= len(SINGLE_ARMS) or collide != (SINGLE_ARMS[arm] in SINGLE_ALIASES) or placement != 1:
                raise ValueError("Invalid ICL1 single-miss arm")
            old_phase = phase + 1 if phase < len(SINGLE_AGES) else len(SWEEP_AGES)
            expected_line = 64 + 20 * old_phase + 6 * (1 ^ visit)
            programmed = (line - 2, SINGLE_AGES[phase]) if phase < len(SINGLE_AGES) else (line, 768)
            if SINGLE_ARMS[arm].startswith("delayed_"):
                programmed = (programmed[0], programmed[1] + SINGLE_DELAY)
            if not failed and (line != expected_line or (anchor_line, age) != programmed):
                raise ValueError("Invalid ICL1 single-miss schedule")
        slot = (visit, mode, placement, phase, arm)
        if slot in slot_keys:
            raise ValueError("Duplicate ICL1 visit")
        slot_keys.add(slot)
        edge, next_edge = witnesses[:4], witnesses[4:8]
        open_age, source = edge_ages(start, (lo, hi), edge, next_edge, beam, line)
        close_age, _ = edge_ages(end, (lo, hi), edge, next_edge, beam, line)
        rows.append(dict(visit=visit, mode=MODES[mode], placement=PLACEMENTS[placement],
                         phase=phases[phase], collide=bool(collide), line=line, flags=failed,
                         physical_helpers=[a & 0x1fffffff, b & 0x1fffffff],
                         helper_pcs=[a, b], anchor=[previous, beam, lo, hi],
                         programmed=[anchor_line, age], gate=[gate_lo, gate_hi],
                         count=[start, end], elapsed=elapsed(start, end),
                         post_beam=[after, after_count], returns=[ret_a, ret_b],
                         edge=edge, next_edge=next_edge, edge_source=source,
                         open_age=open_age, close_age=close_age, tags=[tag_a, tag_b],
                         ri=witnesses[8:]))
        if stamps:
            pre_open, post_close = stamps[:2]
            before, after = elapsed(pre_open, start), elapsed(end, post_close)
            opening_phase = closing_half = cycles = None
            if before in (1, 2) and after in (1, 2):
                opening_phase = 2 * (elapsed(origin, start) % 3) + (2 - before)
                closing_half = after - 1
                cycles = 2 * elapsed(start, end) + closing_half - (2 - before)
            rows[-1].update(opening_phase=opening_phase, closing_half=closing_half,
                            phase_stamps=[pre_open, post_close], elapsed_cpu_cycles=cycles)
            if version == 3:
                launch_phase, gate = divmod(phase, len(NEAR_GATES))
                gate_name = NEAR_GATES[gate]
                programmed = (line - 2, NEAR_AGES[gate]) if gate < len(NEAR_AGES) else (
                    (line, 768) if gate_name == "noncrossing_16" else (line - 2, 2536))
                if not failed and (placement != 0 or (anchor_line, age) != programmed or opening_phase != launch_phase):
                    raise ValueError("Invalid ICL1 near sweep schedule or phase")
                rows[-1].update(gate_name=gate_name, launch_phase=launch_phase)
            else:
                rows[-1].update(arm=SINGLE_ARMS[arm], initial_tags=stamps[2:4],
                                ri_bank=[int(bool(ri & 0x10000)) for ri in witnesses[8:]])
    snapshots = [dict(zip(DEVICES, states[i:i + len(DEVICES)], strict=True))
                 for i in range(0, len(states), len(DEVICES))]
    report = dict(sha256=sha256(raw).hexdigest(), version=version, complete=count, flags=flags, tv=tv,
                  scan=scan, pcs=dict(runner=runner, open=opening, pair=pair, close=close),
                  snapshots=snapshots, rows=rows)
    if stamp:
        report["rcp_count_origin"] = origin
    return report


def contrasts(report):
    if report["version"] == 4:
        yield from single_miss_contrasts(report)
        return
    keys = {tuple(row[k] for k in KEY) for row in report["rows"] if not row["flags"]}
    groups = {(tuple(row[k] for k in KEY), row["mode"], row["collide"]): row
              for row in report["rows"] if not row["flags"]}

    def penalty(key, mode):
        warm, cold = (groups.get((key, mode, collide)) for collide in (False, True))
        return None if warm is None or cold is None else cold["elapsed"] - warm["elapsed"]

    for key in sorted(keys):
        rows = [groups.get((key, mode, collide)) for mode in MODES for collide in (False, True)]
        if any(row is None for row in rows):
            continue
        empty_warm, empty_cold, passing_warm, passing_cold = (row["elapsed"] for row in rows)
        apertures = [row["open_age"] for row in rows]
        visit, placement, phase = key
        guarded = report["version"] == 3
        baseline = (f"noncrossing_16_phase_{rows[0]['launch_phase']}" if guarded
                    else BASELINE.get(phase, "late"))
        if guarded and rows[0]["gate_name"].startswith("prefix_"):
            baseline = None
        references = [penalty((visit, placement, baseline), mode) for mode in MODES]
        penalties = [empty_cold - empty_warm, passing_cold - passing_warm]
        entry = (dict(zip(KEY, key, strict=True)) |
                 dict(empty=penalties[0], passing=penalties[1],
                      interaction=penalties[1] - penalties[0],
                      baseline=baseline,
                      increments=[actual - reference if reference is not None else None
                                  for actual, reference in zip(penalties, references, strict=True)],
                      absolute=[row["elapsed"] for row in rows], openings=apertures,
                      closings=[row["close_age"] for row in rows],
                      common_age=intersection(*apertures) if all(apertures) else None,
                      same_ri_before_bank=len({row["ri"][0] & 0x10000 for row in rows}) == 1))
        if guarded:
            cycles = [row["elapsed_cpu_cycles"] for row in rows]
            entry.update(gate_name=rows[0]["gate_name"], launch_phase=rows[0]["launch_phase"],
                         absolute_cpu_cycles=cycles,
                         collision_cpu_cycles=[cycles[1] - cycles[0], cycles[3] - cycles[2]],
                         interaction_cpu_cycles=cycles[3] - cycles[2] - cycles[1] + cycles[0])
        yield entry


def single_miss_contrasts(report):
    cohorts = {}
    for row in report["rows"]:
        if not row["flags"]:
            cohort = (row["visit"], row["mode"], row["phase"])
            cohorts.setdefault(cohort, {})[row["arm"]] = row

    for (visit, mode, phase), rows in cohorts.items():
        comparisons = {}
        for name, weights in (
            ("a_with_b_hot", (("hot_hot", -1), ("cold_hot", 1))),
            ("b_with_a_hot", (("hot_hot", -1), ("hot_cold", 1))),
            ("a_with_b_cold", (("hot_cold", -1), ("cold_cold", 1))),
            ("b_with_a_cold", (("cold_hot", -1), ("cold_cold", 1))),
            ("two_miss_interaction", tuple(zip(SINGLE_ARMS[:4], (1, -1, -1, 1)))),
            ("aliased_extra_a", (("aliased_hot_a", -1), ("aliased_hot_b", 1))),
        ):
            if any(arm not in rows or rows[arm]["open_age"] is None for arm, _ in weights):
                continue
            age = intersection(*(rows[arm]["open_age"] for arm, _ in weights))
            if not age:
                continue
            comparisons[name] = dict(common_age=age,
                                     elapsed_delta=sum(rows[arm]["elapsed"] * weight for arm, weight in weights),
                                     same_opening_phase=len({rows[arm]["opening_phase"] for arm, _ in weights}) == 1,
                                     same_ri_before_bank=len({rows[arm]["ri_bank"][0] for arm, _ in weights}) == 1)
        delayed = {}
        if "a_with_b_hot" in comparisons:
            warm, a_only = rows["hot_hot"], rows["cold_hot"]
            a_clocks = a_only["elapsed_cpu_cycles"] - warm["elapsed_cpu_cycles"]
            for first, control in (("cold_cold", "delayed_hot_cold"),
                                   ("aliased_hot_b", "delayed_aliased_hot_a")):
                if first not in rows or control not in rows:
                    continue
                pair, paced = rows[first], rows[control]
                if pair["open_age"] is None or paced["open_age"] is None:
                    continue
                start = intersection(pair["open_age"], comparisons["a_with_b_hot"]["common_age"])
                if not start:
                    continue
                # Compare at B after removing the common warm-A issue cost.
                # Round the independent A stall outward to Count ticks.
                lo, hi = start
                age = intersection([lo + a_clocks // 2, hi + (a_clocks + 1) // 2], paced["open_age"])
                if age:
                    delayed[first] = dict(common_b_proxy_age=age, a_extra_cpu_cycles=a_clocks,
                                          residual_cpu_cycles=pair["elapsed_cpu_cycles"] - a_clocks
                                          - paced["elapsed_cpu_cycles"],
                                          same_estimated_b_phase=(pair["opening_phase"] + a_clocks) % 6
                                          == paced["opening_phase"],
                                          same_ri_before_bank=pair["ri_bank"][0] == paced["ri_bank"][0])
        yield dict(visit=visit, mode=mode, phase=phase, comparisons=comparisons, delayed_b=delayed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    _, expected = PROFILES[report["version"]]
    return int(bool(report["flags"]) or report["complete"] != expected)


if __name__ == "__main__":
    raise SystemExit(main())
