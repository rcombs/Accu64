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
TAP_STAMP = struct.Struct(">3I")
PAIR_TAPS = struct.Struct(">4I")
SINGLE_STAMP = struct.Struct(">5I")
REFRESH_STAMP = struct.Struct(">12I")
PRIMER_STAMP = struct.Struct(">13I")
SOURCE_STAMP = struct.Struct(">8I")
ARRIVAL_STAMP = struct.Struct(">13I")
FILL_STAMP = struct.Struct(">16I")
MODES = ("empty", "passing")
PLACEMENTS = ("near_24000", "far_80000")
PHASES = ("before", "edge_before", "edge_after", "after", "late", "late_24",
          "crossing_16", "noncrossing_16")
SWEEP_AGES = tuple(range(2900, 2979, 6))
SWEEP_PHASES = tuple(f"age_{age}" for age in SWEEP_AGES) + ("late",)
NEAR_AGES = tuple(range(2512, 2561, 8))
NEAR_GATES = tuple(f"age_{age}_16" for age in NEAR_AGES) + ("prefix_7", "prefix_8", "noncrossing_16")
NEAR_PHASES = tuple(f"{gate}_phase_{phase}" for phase in range(6) for gate in NEAR_GATES)
TAP_GATES = ("prefix_7", "prefix_8", "prefix_9", "noncrossing_16")
TAP_PHASES = tuple(f"{gate}_phase_{phase}" for phase in range(6) for gate in TAP_GATES)
SINGLE_AGES = SWEEP_AGES[1:7]
SINGLE_PHASES = tuple(f"age_{age}" for age in SINGLE_AGES) + ("late",)
SINGLE_ARMS = ("hot_hot", "cold_hot", "hot_cold", "cold_cold", "aliased_hot_a", "aliased_hot_b",
               "delayed_hot_cold", "delayed_aliased_hot_a")
SINGLE_ALIASES = {"aliased_hot_a", "aliased_hot_b", "delayed_aliased_hot_a"}
PRIMED_SINGLE_PROFILES = (15, 16)
SINGLE_PROFILES = (4, 6, 13, 14, *PRIMED_SINGLE_PROFILES)
REFRESH_PROFILES = range(8, 13)
ARRIVAL_PROFILE = 22
ARRIVAL_GATES = (2940, 2948, 2956, 2960, 2964, 2967, 2969, 2970, 2971, 2972, 2973, 2974,
                 2975, 2976, 2977, 2978, 2980, 2982, 2986, 2992, 3000, 3010, 3020, 3034, 3048, 3064)
ARRIVAL_REPEATS = 12
FILL_PROFILE = 27
FILL_GATES = (2880, *range(2970, 2976), 3064)
FILL_PATHS = ("original cold demand", "stamped cold demand", "stamped warm demand",
              "cold Fill I", "resident Fill I", "resident sham")
FILL_REPEATS = 6 * len(FILL_PATHS)
EXIT_PROFILE = 30
DEFAULT_COMPARE_PROFILE = 31
EXIT_GATES = (2840, 2970, 2972, 2974)
EXIT_PATHS = (1, 2, 3, 5)
EXIT_LEADS = ((60, 63, 66), (102, 105, 108))
EXIT_REPEATS = 6 * len(EXIT_PATHS) * len(EXIT_LEADS[0])
COMPARE_PROFILES = (6, *REFRESH_PROFILES, 13, 14, 16, ARRIVAL_PROFILE, FILL_PROFILE, EXIT_PROFILE)
REFRESH_TREATMENTS = ("read-sham", "enable-write", "pause")
PRIMERS = ("none", "same-page", "next-page")
REMOTE_READS = ("none", "other-bank", "other-device")
BASELINE = {"crossing_16": "noncrossing_16", "noncrossing_16": "noncrossing_16"}
ROWS = 2 * len(MODES) * len(PLACEMENTS) * len(PHASES) * 2
SWEEP_ROWS = 2 * len(MODES) * len(SWEEP_PHASES) * 2
NEAR_ROWS = 2 * len(MODES) * len(NEAR_PHASES) * 2
TAP_ROWS = 2 * len(MODES) * len(TAP_PHASES) * 4
SINGLE_ROWS = 2 * len(MODES) * len(SINGLE_PHASES) * len(SINGLE_ARMS)
REFRESH_ROWS = 2 * len(MODES) * len(SINGLE_PHASES) * len(REFRESH_TREATMENTS) * 2
PROFILES = {1: (PHASES, ROWS), DEFAULT_COMPARE_PROFILE: (PHASES, ROWS),
            2: (SWEEP_PHASES, SWEEP_ROWS), 3: (NEAR_PHASES, NEAR_ROWS),
            4: (SINGLE_PHASES, SINGLE_ROWS), 5: (TAP_PHASES, TAP_ROWS), 6: (SINGLE_PHASES, SINGLE_ROWS),
            7: (TAP_PHASES, TAP_ROWS), 8: (SINGLE_PHASES, REFRESH_ROWS),
            9: (SINGLE_PHASES, REFRESH_ROWS), 10: (SINGLE_PHASES, REFRESH_ROWS),
            11: (SINGLE_PHASES, REFRESH_ROWS), 12: (SINGLE_PHASES, REFRESH_ROWS),
            13: (SINGLE_PHASES, SINGLE_ROWS), 14: (SINGLE_PHASES, SINGLE_ROWS),
            15: (SINGLE_PHASES, SINGLE_ROWS), 16: (SINGLE_PHASES, SINGLE_ROWS),
            ARRIVAL_PROFILE: (tuple(f"gate_{age}" for age in ARRIVAL_GATES),
                              4 * len(ARRIVAL_GATES) * ARRIVAL_REPEATS),
            FILL_PROFILE: (tuple(f"gate_{age}" for age in FILL_GATES),
                           4 * len(FILL_GATES) * FILL_REPEATS),
            EXIT_PROFILE: (tuple(f"gate_{age}" for age in EXIT_GATES),
                           4 * len(EXIT_GATES) * EXIT_REPEATS)}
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
    stamp = {3: PHASE_STAMP, 4: SINGLE_STAMP, 5: TAP_STAMP, 6: SINGLE_STAMP,
             7: PAIR_TAPS, 8: REFRESH_STAMP, 9: PRIMER_STAMP, 10: PRIMER_STAMP,
             11: PRIMER_STAMP, 12: PRIMER_STAMP, 13: SOURCE_STAMP, 14: SOURCE_STAMP,
             15: SINGLE_STAMP, 16: SINGLE_STAMP, ARRIVAL_PROFILE: ARRIVAL_STAMP,
             FILL_PROFILE: FILL_STAMP, EXIT_PROFILE: FILL_STAMP}.get(version)
    hold_exit = version == EXIT_PROFILE
    fill = version == FILL_PROFILE or hold_exit
    arrival = version == ARRIVAL_PROFILE or fill
    tapped = version in (5, 7)
    source_probe = version in (13, 14)
    tail_header = 8 if source_probe else 4
    tail_bytes = tail_header + count * stamp.size if stamp else 0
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
        stamps = stamp.unpack_from(raw, row_end + tail_header + index * stamp.size) if stamp else ()
        arm = collide
        treatment = None
        if arrival:
            arm = stamps[4]
            repeats = EXIT_REPEATS if hold_exit else FILL_REPEATS if fill else ARRIVAL_REPEATS
            gates = EXIT_GATES if hold_exit else FILL_GATES if fill else ARRIVAL_GATES
            repeat = index % repeats
            ordered = repeats - 1 - repeat if visit else repeat
            path = ordered // 6 if fill else 0
            lead_index = 0
            if hold_exit:
                lead_index, slot = divmod(path, len(EXIT_PATHS))
                path = EXIT_PATHS[slot]
            expected_arm = 0 if path in (2, 4, 5) else 6
            if not failed and (arm != expected_arm or placement != 1 or collide or line != 124 or
                               (anchor_line, age) != (122, gates[phase]) or
                               fill and stamps[13] != path + lead_index * len(FILL_PATHS)):
                raise ValueError("Invalid ICL1 arrival schedule")
        elif version in SINGLE_PROFILES:
            arm = stamps[4]
            if arm >= len(SINGLE_ARMS) or collide != (SINGLE_ARMS[arm] in SINGLE_ALIASES) or placement != 1:
                raise ValueError("Invalid ICL1 single-miss arm")
            old_phase = phase + 1 if phase < len(SINGLE_AGES) else len(SWEEP_AGES)
            expected_line = 64 + 20 * old_phase + 6 * (1 ^ visit)
            programmed = (line - 2, SINGLE_AGES[phase]) if phase < len(SINGLE_AGES) else (line, 768)
            if SINGLE_ARMS[arm].startswith("delayed_"):
                delay = 22 if version in PRIMED_SINGLE_PROFILES else 25
                programmed = (programmed[0], programmed[1] + delay)
            if not failed and (line != expected_line or (anchor_line, age) != programmed):
                raise ValueError("Invalid ICL1 single-miss schedule")
        elif version in REFRESH_PROFILES:
            arm, treatment = stamps[4:6]
            plan = index % 6
            if visit:
                plan = 5 - plan
            programmed = (line - 2, SINGLE_AGES[phase]) if phase < len(SINGLE_AGES) else (line, 768)
            expected_arm = 2 if version >= 10 or plan & 1 else 0
            if version == 12:
                expected_treatment = (0, 8, 0x48)[plan % 3] | (2 if plan >= 3 else 0)
            elif version == 11:
                expected_treatment = 16 * (plan % 3) | (8 if plan >= 3 else 4) | 2
            elif version == 10:
                expected_treatment = 4 * (plan % 3) | (2 if plan >= 3 else 0)
            else:
                expected_treatment = plan // 2
            if (arm != expected_arm or treatment != expected_treatment or collide or placement != 1
                    or not failed and (line != 124 or (anchor_line, age) != programmed)):
                raise ValueError("Invalid ICL1 refresh schedule")
        elif tapped:
            arm = (index % 4) ^ (3 if visit else 0)
            if collide != arm & 1:
                raise ValueError("Invalid ICL1 checkpoint arm")
        slot = (visit, mode, placement, phase, arm, repeat if arrival else treatment)
        if slot in slot_keys:
            raise ValueError("Duplicate ICL1 visit")
        slot_keys.add(slot)
        edge, next_edge = witnesses[:4], witnesses[4:8]
        open_age, source = edge_ages(start, (lo, hi), edge, next_edge, beam, line)
        close_age, _ = edge_ages(end, (lo, hi), edge, next_edge, beam, line)
        if version == DEFAULT_COMPARE_PROFILE and phases[phase] == "edge_after" and source:
            source = "vi_compare"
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
            if version == 3 or tapped:
                gates = TAP_GATES if tapped else NEAR_GATES
                launch_phase, gate = divmod(phase, len(gates))
                gate_name = gates[gate]
                if version == 3 and gate < len(NEAR_AGES):
                    programmed = (line - 2, NEAR_AGES[gate])
                else:
                    programmed = (line, 768) if gate_name == "noncrossing_16" else (line - 2, 2536)
                if not failed and (placement != 0 or (anchor_line, age) != programmed or opening_phase != launch_phase):
                    raise ValueError("Invalid ICL1 near sweep schedule or phase")
                rows[-1].update(gate_name=gate_name, launch_phase=launch_phase)
                if tapped:
                    wanted_line = 136 if gate_name == "noncrossing_16" else 128
                    if not failed and wanted_line != line:
                        raise ValueError("Invalid ICL1 checkpoint scanline")
                    observed = bool(arm & 2)
                    names = ("b",) if version == 5 else ("a", "b")
                    taps = stamps[2:]
                    positions = [elapsed(start, value) for value in taps]
                    valid = (positions == sorted(set(positions)) and positions[-1] < elapsed(start, end)
                             if observed else all(value == 0 for value in taps))
                    if not failed and not valid:
                        raise ValueError("Invalid ICL1 checkpoint Count")
                    rows[-1]["witnessed"] = observed
                    if observed and cycles is not None:
                        cuts = {name: [2 * pos - (2 - before), 2 * pos - (2 - before) + 1]
                                for name, pos in zip(names, positions, strict=True)}
                        rows[-1].update(tap_count=dict(zip(names, taps, strict=True)), tap_cpu_cycles=cuts,
                                        after_b_cpu_cycles=[cycles - cuts["b"][1], cycles - cuts["b"][0]])
            else:
                rows[-1].update(arm=SINGLE_ARMS[arm], initial_tags=stamps[2:4],
                                ri_bank=[int(bool(ri & 0x10000)) for ri in witnesses[8:]])
                if version in COMPARE_PROFILES:
                    rows[-1].update(anchor_source="vi_compare",
                                    from_compare=[relative(hi, start), relative(lo, start)])
                if source_probe:
                    marks = dict(zip(("runner_entry", "after_warm", "before_launch"), stamps[5:], strict=True))
                    rows[-1].update(bank_status=marks, b_bank_dirty=bool(marks["before_launch"] & 0x400))
                elif arrival:
                    cause, refresh, b0, b1, near_lo, near_hi, far_lo, far_hi = stamps[5:13]
                    first = (cause & -cause).bit_length() - 1 - 12 if 0 < cause < 127 else None
                    bank = [(refresh >> bit) & 1 for bit in range(1, 5)]
                    delay = ordered % 6
                    rows[-1].update(repeat=repeat, launch_delay=delay, cause_bits=cause,
                                    first_irq_cpu_clock=first, refresh_paused=bool(refresh & 1),
                                    local_ri_bank=bank, return_stamps=[b0, b1],
                                    near_irq=[near_lo, near_hi], far_irq=[far_lo, far_hi])
                    if fill:
                        entry0, entry1 = stamps[14:16]
                        rows[-1].update(path=FILL_PATHS[path], path_index=path, entered=[entry0, entry1])
                    if hold_exit:
                        rows[-1]["a_delay"] = EXIT_LEADS[mode][lead_index]
                    if cycles is not None and not failed:
                        half = elapsed(b0, b1)
                        if half not in (0, 1):
                            raise ValueError("Invalid ICL1 return Count half")
                        returned = 2 * elapsed(start, b0) + half - opening_phase % 2
                        rows[-1].update(return_cpu_clocks=returned, return_to_close=cycles - returned)
                        if fill and path in (1, 2):
                            entry_half = elapsed(entry0, entry1)
                            if entry_half not in (0, 1):
                                raise ValueError("Invalid ICL1 first-instruction Count half")
                            entered = 2 * elapsed(start, entry0) + entry_half - opening_phase % 2
                            if entered >= returned:
                                raise ValueError("First-instruction stamp followed the return")
                            rows[-1].update(entry_cpu_clocks=entered, entry_to_return=returned - entered)
                elif version in REFRESH_PROFILES:
                    enabled = 1 << 17
                    opened, before_ri, inside, closed, last, restored = stamps[6:12]
                    rows[-1]["refresh_gate"] = dict(
                        treatment=REFRESH_TREATMENTS[treatment & 3], open=opened, before=before_ri,
                        inside=inside, close=closed, last=last, restored=restored,
                        to_launch=elapsed(opened, start), duration=elapsed(opened, closed),
                        enabled_samples=[bool(word & enabled) for word in (before_ri, inside, last, restored)])
                    if version == 12:
                        rows[-1].update(primer=("dirty-next-page" if treatment & 0x40 else
                                                "clean-next-page" if treatment & 8 else "none"),
                                        bank_status=stamps[12], b_bank_dirty=bool(stamps[12] & 0x400))
                    elif version >= 10:
                        rows[-1].update(primer=PRIMERS[(treatment & 12) >> 2], prime_word=stamps[12])
                    if version == 11:
                        rows[-1]["last_read"] = REMOTE_READS[treatment >> 4]
    snapshots = [dict(zip(DEVICES, states[i:i + len(DEVICES)], strict=True))
                 for i in range(0, len(states), len(DEVICES))]
    report = dict(sha256=sha256(raw).hexdigest(), version=version, complete=count, flags=flags, tv=tv,
                  scan=scan, pcs=dict(runner=runner, open=opening, pair=pair, close=close),
                  snapshots=snapshots, rows=rows)
    if stamp:
        report["rcp_count_origin"] = origin
    if source_probe:
        report["test_entry_bank_status"], = struct.unpack_from(">I", raw, row_end + 4)
        report["packet_physical"] = 0x1b0000 if version == 14 else 0x260000
    return report


def contrasts(report):
    if report["version"] == ARRIVAL_PROFILE:
        return
    if report["version"] in REFRESH_PROFILES:
        # Each arm carries its measured opening phase and compare aperture.
        # The diagnostic intentionally varies refresh history across arms.
        return
    if report["version"] in SINGLE_PROFILES:
        yield from single_miss_contrasts(report)
        return
    if report["version"] in (5, 7):
        yield from checkpoint_contrasts(report)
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


def checkpoint_contrasts(report):
    pairs = {}
    for row in report["rows"]:
        if not row["flags"] and row["open_age"] is not None:
            key = (row["visit"], row["mode"], row["phase"], row["collide"])
            pairs.setdefault(key, {})[row["witnessed"]] = row
    for (visit, mode, phase, collide), pair in pairs.items():
        if len(pair) != 2:
            continue
        sham, tap = pair[False], pair[True]
        yield dict(visit=visit, mode=mode, phase=phase, collide=collide,
                   common_age=intersection(sham["open_age"], tap["open_age"]),
                   same_ri_bank=[bool(x & 0x10000) == bool(y & 0x10000)
                                 for x, y in zip(sham["ri"], tap["ri"], strict=True)],
                   clocks=[sham["elapsed_cpu_cycles"], tap["elapsed_cpu_cycles"]],
                   taps=tap["tap_cpu_cycles"], after_b=tap["after_b_cpu_cycles"])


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
