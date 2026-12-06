#!/usr/bin/env python3
"""Decode the matched AA0 and AA1 runs of the retained mapped RDP fixture."""

import argparse
import json
from pathlib import Path

from check_rdp_vi_fetch import (
    FIRST, HEADER, LINES, MODES, NTSC_RGBA16, OFFER_COUNT, STEP, VI_NAMES, subtract, union,
)
from check_rdp_vi_retained import (
    EVENTS, FIRST_POLL, INTERVALS, POLL_STEP, READOUTS, TRIAL, VISITS,
    compare, functional_issues as retained_issues, phase_summary, trial,
)

AA_CONTROLS = {"aa0": NTSC_RGBA16, "aa1": NTSC_RGBA16 | 0x100}
TRIALS_PER_AA = len(LINES) * VISITS * len(READOUTS) * len(MODES)
TRIALS = TRIALS_PER_AA * len(AA_CONTROLS)
SIZE = HEADER.size + (len(MODES) + TRIALS) * TRIAL.size

# The first two cold boots cover both launch phases. Allow 1024 Count
# on each side and round out to 500 Count before the third-boot holdout.
BANDS = {
    "aa0": {
        "fetch": (95000, 99000), "dp_mi_only": (97500, 101000),
        "dp_with_cursor": (97500, 101500), "post_fetch_dp": (0, 4500),
    },
    "aa1": {
        "fetch": (28000, 31500), "dp_mi_only": (28500, 32500),
        "dp_with_cursor": (28500, 32500), "post_fetch_dp": (-1500, 3000),
    },
    "aa0_minus_aa1": {
        "fetch": (65500, 70000), "dp_mi_only": (66500, 71500),
        "dp_with_cursor": (66500, 72000), "post_fetch_dp": (-1000, 4500),
    },
}


def difference(a, b):
    return subtract(a, b) if a is not None and b is not None else None


def group_contrasts(aa0, aa1):
    return dict(
        scanout_delta={event: difference(aa0["contrasts"][event], aa1["contrasts"][event])
                       for event in EVENTS},
        absolute_delta={
            observer: {
                mode: {event: difference(aa0[observer][mode][event], aa1[observer][mode][event])
                       for event in INTERVALS}
                for mode in MODES
            }
            for observer in READOUTS
        },
        final_end={
            observer: {mode: subtract(aa0[observer][mode]["offers"][-1]["count"],
                                      aa1[observer][mode]["offers"][-1]["count"]) for mode in MODES}
            for observer in READOUTS
        },
    )


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    schedule = (24, STEP, FIRST, OFFER_COUNT, FIRST_POLL, POLL_STEP, VISITS, *LINES)
    if h[:3] != (0x52564631, 4, 1) or h[14:23] != schedule:
        raise ValueError("Invalid retained AA packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: trial(next(rows)) for mode in MODES}
    aa_phases = {aa: {line: [] for line in LINES} for aa in AA_CONTROLS}
    paired = {line: [] for line in LINES}
    for line in LINES:
        for _ in range(VISITS):
            for aa, phases in aa_phases.items():
                visit = {observer: {mode: trial(next(rows)) for mode in MODES} for observer in READOUTS}
                visit["contrasts"] = compare(visit)
                phases[line].append(visit)
            paired[line].append(group_contrasts(*(phases[line][-1] for phases in aa_phases.values())))
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37], warmup=warm,
                aa_phases=aa_phases, aa0_minus_aa1=paired)


def functional_issues(data):
    if (data["failed"], data["attempted"], data["complete"]) != (0, TRIALS, TRIALS):
        return [f"Setup {data['failed']:#x}, {data['complete']}/{TRIALS} completed"]
    return [
        f"{aa}: {problem}"
        for aa, control in AA_CONTROLS.items()
        for problem in retained_issues(
            dict(data, phases=data["aa_phases"][aa], attempted=TRIALS_PER_AA, complete=TRIALS_PER_AA),
            measured_control=control,
        )
    ]


def timing_issues(data):
    problems = []
    for line, visits in data["aa0_minus_aa1"].items():
        for index, visit in enumerate(visits):
            contrasts = {aa: phases[line][index]["contrasts"] for aa, phases in data["aa_phases"].items()}
            contrasts["aa0_minus_aa1"] = visit["scanout_delta"]
            for group, bands in BANDS.items():
                for event, (lo, hi) in bands.items():
                    actual = contrasts[group][event]
                    if actual is None or not lo <= actual[0] <= actual[1] <= hi:
                        problems.append(f"VI {line} visit {index + 1} {group} {event} {actual}, expected [{lo}, {hi}]")
    return problems


def summarize_brackets(rows):
    return union(rows) if all(row is not None for row in rows) else None


def summary(data):
    paired = {}
    for line, visits in data["aa0_minus_aa1"].items():
        paired[line] = dict(
            scanout_delta={event: summarize_brackets([row["scanout_delta"][event] for row in visits])
                           for event in EVENTS},
            absolute_delta={
                observer: {
                    mode: {event: summarize_brackets([row["absolute_delta"][observer][mode][event] for row in visits])
                           for event in INTERVALS}
                    for mode in MODES
                }
                for observer in READOUTS
            },
            final_end={
                observer: {mode: union([row["final_end"][observer][mode] for row in visits]) for mode in MODES}
                for observer in READOUTS
            },
        )
    problems = functional_issues(data)
    return dict(
        complete=data["complete"], functional_issues=problems,
        timing_issues=timing_issues(data) if not problems else None, qualified_bands=BANDS,
        aa_phases={aa: phase_summary(dict(phases=phases)) for aa, phases in data["aa_phases"].items()},
        aa0_minus_aa1=paired,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify completed work and observations")
    parser.add_argument("--check-timing", action="store_true", help="score the console-qualified AA contrasts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            problems = functional_issues(data)
            if args.check_timing and not problems:
                problems = timing_issues(data)
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
