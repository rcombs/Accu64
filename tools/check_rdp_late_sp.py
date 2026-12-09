#!/usr/bin/env python3
"""Decode late SP DMA draw retirement and the preserved matched-END NOP control."""

import argparse
import json
from pathlib import Path

from check_rdp_sp_fetch import (
    EVENTS, LEARNED, MI_DP, OFFSETS, ROW_ROUNDS, RUNS, bracket, compare, inspect_run, interval, parse, row,
)

ID = 1162
Z_OFF_ARMS = (5, 6)
Z_RUNS = 7
FIELDS = ("epoch", "before_lo", "before_hi", "mi_before", "after_lo", "after_hi", "mi_after",
          "released", "held_lo", "held_hi", "held_remaining", "held_status")
FORMATS = "dddxddxddddx"

# Cold A and B, including targeted visits. Round the draw envelopes
# outward to 250 Count after allowing 256 Count per side.
DRAW_TAIL = {"blank": (9250, 10000), "visible": (13750, 16000)}
NOP_TAIL = (-600, 600)
# The extended visit includes two additional draws. Its cold visible spread
# is wider, while the original five-arm cartridge keeps its own envelope.
Z_CONTROL_VISIBLE_TAIL = (13250, 16000)
Z_UPDATE_INTERACTION = (2400, 3500)


def decode_pair(active, sham):
    for index, arm in enumerate((active, sham)):
        late = arm["late"]
        current = bracket(arm, "fetched_lo", "fetched_hi")
        release = bracket(arm, "release_lo", "release_hi")
        dp = bracket(arm, "dp_lo", "dp_hi")
        if not (current[1] <= late["held_lo"] <= late["held_hi"] <= late["before_lo"] <= late["before_hi"]
                <= release[0] <= release[1] <= late["after_lo"] <= late["after_hi"]):
            raise ValueError("Invalid terminal CURRENT, SP hold or release order")
        if (late["held_status"] & 15) != 1 or late["held_remaining"] != ROW_ROUNDS:
            raise ValueError("SP was not parked at terminal CURRENT")
        if late["released"] != (index == 0 and not late["mi_before"] & MI_DP):
            raise ValueError("Wrong conditional SP HALT write")
        if arm["sp_progress"][3]["lo"] < dp[1]:
            raise ValueError("Misordered terminal SP progress sample")
        counts = dict(final_end=bracket(arm["offers"][-1]), terminal_current=current, release=release,
                      raw_dp=dp, mi_before=bracket(late, "before_lo", "before_hi"),
                      mi_after=bracket(late, "after_lo", "after_hi"))
        arm["absolute_count"] = {key: [(late["epoch"] + stamp) & 0xffffffff for stamp in value]
                                 for key, value in counts.items()}

    progressed = ROW_ROUNDS - active["sp_progress"][3]["remaining"]
    mi_clear = all(not (arm["late"]["mi_before"] | arm["late"]["mi_after"]) & MI_DP for arm in (active, sham))
    return dict(intervals=compare(active, sham), eligible=bool(mi_clear and active["late"]["released"] and progressed),
                dp_clear_at_both_writes=mi_clear, completed_sp_rows=progressed)


def depth_interaction(draw, runs, visible):
    active, sham = (runs[arm] for arm in Z_OFF_ARMS)
    z_off = decode_pair(active, sham)
    cursor_matched = [all(c["before"] == c["after"] == 0 for c in pair["intervals"]["cursor"])
                      for pair in (draw, z_off)]
    strict = not visible and all(cursor_matched) and draw["eligible"] and z_off["eligible"]
    return dict(z_off=z_off, matched_pre_release_cursors=cursor_matched, strict=strict,
                z_off_minus_z_on_sham=compare(sham, runs[1]),
                z_on_minus_z_off={event: interval(draw["intervals"][event], z_off["intervals"][event])
                                  for event in EVENTS})


def evaluate(runs_by_cohort):
    cohorts = []
    for i, runs in enumerate(runs_by_cohort):
        visible = i >= 2
        with_depth_control = len(runs) == Z_RUNS
        if len(runs) not in (RUNS, Z_RUNS):
            raise ValueError(f"Visit {i} does not contain all arms")
        schedule = [o["lo"] for o in runs[LEARNED]["offers"]]
        inspect_run(runs[LEARNED], LEARNED, [2048 + 8192 * k for k in range(len(OFFSETS))], visible)
        for arm, run in enumerate(runs[:LEARNED]):
            inspect_run(run, arm, schedule, visible,
                        late_released=bool(run["late"]["released"]) if arm < 2 else None)
        for key in ("from", "end", "source", "origin", "horizontal"):
            if len({run[key] for run in runs}) != 1:
                raise ValueError(f"Visit {i} {key} changed between arms")
        hashes = [r["command_hash"] for r in runs]
        if not hashes[0] == hashes[1] == hashes[LEARNED] or hashes[2] != hashes[3] or hashes[0] == hashes[2]:
            raise ValueError(f"Visit {i} active and sham command hashes")
        draw = decode_pair(*runs[:2])
        cohort = dict(visible=visible, reversed=bool(i & 1), arms=runs, draw=draw,
                      nop=compare(*runs[2:4]))
        if with_depth_control:
            for arm in Z_OFF_ARMS:
                run = runs[arm]
                inspect_run(run, arm, schedule, visible, late_released=bool(run["late"]["released"]),
                            depth_update=False)
            if hashes[5] != hashes[6] or hashes[5] in (hashes[0], hashes[2]):
                raise ValueError(f"Visit {i} Z-off command hashes")
            cohort["depth_update"] = depth_interaction(draw, runs, visible)
        cohorts.append(cohort)
    if len(cohorts) != 4:
        raise ValueError("Expected two reciprocal cohorts per aperture")
    return cohorts


def decode(text, generation=None):
    generation, score, records = parse(text, generation, test_id=ID, prefix="RDPLATESPFETCH")
    if score[0] not in ("MATCH", "DIFFERENT"):
        raise ValueError(f"Guest row {ID} did not match: {score[0]} {score[1]}")
    batch = text.split(f"ACCU64/1 BEGIN {generation} ", 1)[1].split(f"ACCU64/1 END {generation}\n", 1)[0]
    late = {}
    for line in batch.splitlines():
        if line.startswith("ACCU64/1 RDPLATESP "):
            _, _, index, *words = line.split()
            index = int(index)
            if index in late:
                raise ValueError(f"Duplicate late release record {index}")
            late[index] = dict(zip(FIELDS, (int(word, 16 if fmt == "x" else 10)
                                           for word, fmt in zip(words, FORMATS, strict=True)), strict=True))
    num_runs = Z_RUNS if (ID, 4 * RUNS) in records[""] else RUNS
    late_arms = (0, 1, *Z_OFF_ARMS) if num_runs == Z_RUNS else (0, 1)
    if sorted(late) != [i * num_runs + arm for i in range(4) for arm in late_arms]:
        raise ValueError("Missing late release records")
    runs = []
    for i in range(4):
        group = [row(records, i * num_runs + arm, test_id=ID) for arm in range(num_runs)]
        for arm in late_arms:
            group[arm]["late"] = late[i * num_runs + arm]
        runs.append(group)
    cohorts = evaluate(runs)
    for i, c in enumerate(cohorts):
        for w, pair in enumerate((c["draw"]["intervals"], c["nop"])):
            logged = records["DELTA"][i, w]
            if [pair[key] for key in EVENTS] != [bracket(logged, f"{k}_lo", f"{k}_hi") for k in ("fetch", "dp", "tail")]:
                raise ValueError(f"Visit {i} signed timing record")
    return dict(generation=generation, rom_result=score, cohorts=cohorts)


def timing_issues(cohorts):
    problems = []
    for i, cohort in enumerate(cohorts):
        mode = "visible" if cohort["visible"] else "blank"
        draw = cohort["draw"]
        if not draw["eligible"]:
            problems.append(f"Visit {i} {mode}: no eligible post-fetch draw comparison")
        else:
            actual = draw["intervals"]["current_to_dp"]
            lo, hi = DRAW_TAIL[mode]
            if cohort["visible"] and "depth_update" in cohort:
                lo, hi = Z_CONTROL_VISIBLE_TAIL
            if not lo <= actual[0] <= actual[1] <= hi:
                problems.append(f"Visit {i} {mode} draw tail {actual} outside [{lo}, {hi}]")
        nop = cohort["nop"]["current_to_dp"]
        if not NOP_TAIL[0] <= nop[0] <= 0 <= nop[1] <= NOP_TAIL[1]:
            problems.append(f"Visit {i} {mode} NOP tail {nop} outside its zero-spanning band")
    return problems


def depth_timing_issues(cohorts):
    strict = [(i, c["depth_update"]) for i, c in enumerate(cohorts)
              if "depth_update" in c and c["depth_update"]["strict"]]
    if not strict:
        return ["No eligible blank-video Z-update interaction"]
    lo, hi = Z_UPDATE_INTERACTION
    problems = []
    for i, result in strict:
        actual = result["z_on_minus_z_off"]["current_to_dp"]
        if not lo <= actual[0] <= actual[1] <= hi:
            problems.append(f"Visit {i} Z-update interaction {actual} outside [{lo}, {hi}]")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--generation", type=int)
    parser.add_argument("--check-timing", action="store_true", help="verify eligible draw tails and NOP controls")
    parser.add_argument("--check-z-update", action="store_true", help="also verify the blank-video Z-update contrast")
    args = parser.parse_args()
    try:
        decoded = decode(args.transcript.read_text(), args.generation)
        decoded["timing_issues"] = timing_issues(decoded["cohorts"])
        if args.check_z_update or any("depth_update" in c for c in decoded["cohorts"]):
            decoded["depth_timing_issues"] = depth_timing_issues(decoded["cohorts"])
        problems = decoded["timing_issues"] if args.check_timing or args.check_z_update else []
        if args.check_z_update:
            problems = problems + decoded["depth_timing_issues"]
        if problems:
            raise ValueError("\n".join(problems))
    except (KeyError, OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(decoded, indent=2))
    return decoded["rom_result"][0] != "MATCH"


if __name__ == "__main__":
    raise SystemExit(main())
