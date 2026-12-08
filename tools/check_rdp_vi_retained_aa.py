#!/usr/bin/env python3
"""Decode the matched AA0 and AA1 runs of the retained mapped RDP fixture."""

import argparse
import json
from itertools import product
from pathlib import Path
import struct

from check_rdp_vi_fetch import (
    FIRST, HEADER, LINES, MI_DP, MODES, NTSC_RGBA16, OFFER_COUNT, STEP, VI_NAMES, subtract, union,
)
from check_rdp_vi_retained import (
    EVENTS, FIRST_POLL, INTERVALS, POLL_STEP, READOUTS, TRIAL, VISITS,
    compare, cursor, functional_issues as retained_issues, phase_summary, trial,
)

AA_CONTROLS = {"aa0": NTSC_RGBA16, "aa1": NTSC_RGBA16 | 0x100}
TRIALS_PER_AA = len(LINES) * VISITS * len(READOUTS) * len(MODES)
TRIALS = TRIALS_PER_AA * len(AA_CONTROLS)
SIZE = HEADER.size + (len(MODES) + TRIALS) * TRIAL.size
WINDOW_OFFSETS = (5992, 14920)
MATCHED_OFFSETS = (6016, 14976)
WINDOW_BYTES = 512
WINDOW_SAMPLES = 16
CURSOR_SAMPLE = struct.Struct(">12I")
CURSOR_TRIAL_SIZE = TRIAL.size + len(WINDOW_OFFSETS) * WINDOW_SAMPLES * CURSOR_SAMPLE.size
CURSOR_SIZE = HEADER.size + (len(MODES) + TRIALS) * CURSOR_TRIAL_SIZE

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


def cursor_trial(raw, start):
    row = trial(TRIAL.unpack_from(raw))
    packets = iter(CURSOR_SAMPLE.iter_unpack(raw[TRIAL.size:]))
    last = row["offers"][-1]["count"]
    windows = {}
    for window in WINDOW_OFFSETS:
        samples = []
        for _ in range(WINDOW_SAMPLES):
            words = next(packets)
            if not any(words):
                continue
            below, first = cursor(words[:3]), cursor(words[3:6])
            if not below or not first:
                raise ValueError("Incomplete CURRENT bracket")
            status, beam, confirm, mi_before, mi_after, checked_at = words[6:]
            crossing = [max(below["count"][0], last[0]), first["count"][1]]
            samples.append(dict(below=below, first=first, status=status, beam=beam, confirmed_current=confirm,
                                mi_before=mi_before, mi_after=mi_after, checked_at=checked_at,
                                offset=first["current"] - start, from_final_end=subtract(crossing, last),
                                exact=first["current"] == confirm and not (mi_before | mi_after) & MI_DP))
        windows[window] = samples
    row["cursor_windows"] = windows
    return row


def same_cursor(aa0, aa1):
    """Find the same observed cursor with raw DP clear in all four apertures."""
    paired = {}
    rows = [visit["mi_and_current"][mode] for visit, mode in product((aa0, aa1), MODES)]
    for window in WINDOW_OFFSETS:
        matched = {}
        observed = [{s["offset"]: s["from_final_end"] for s in row["cursor_windows"][window] if s["exact"]}
                    for row in rows]
        common = sorted(set.intersection(*(set(samples) for samples in observed)))
        for offset in common:
            blank0, visible0, blank1, visible1 = (samples[offset] for samples in observed)
            penalty0, penalty1 = subtract(visible0, blank0), subtract(visible1, blank1)
            matched[offset] = dict(aa0_blank=blank0, aa0_visible=visible0, aa0_visible_minus_blank=penalty0,
                                   aa1_blank=blank1, aa1_visible=visible1, aa1_visible_minus_blank=penalty1,
                                   aa0_minus_aa1_visibility=subtract(penalty0, penalty1))
        paired[window] = matched
    return paired


def decode(raw):
    if len(raw) not in (SIZE, CURSOR_SIZE):
        raise ValueError(f"Expected {SIZE} or {CURSOR_SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    version = 8 if len(raw) == CURSOR_SIZE else 4
    schedule = (24, STEP, FIRST, OFFER_COUNT, FIRST_POLL, POLL_STEP, VISITS, *LINES)
    if h[:3] != (0x52564631, version, 1) or h[14:23] != schedule:
        raise ValueError("Invalid retained AA packet header")
    if version == 8:
        rows = (cursor_trial(raw[i:i + CURSOR_TRIAL_SIZE], h[8])
                for i in range(HEADER.size, len(raw), CURSOR_TRIAL_SIZE))
    else:
        rows = (trial(words) for words in TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: next(rows) for mode in MODES}
    aa_phases = {aa: {line: [] for line in LINES} for aa in AA_CONTROLS}
    paired = {line: [] for line in LINES}
    for line in LINES:
        for _ in range(VISITS):
            for phases in aa_phases.values():
                visit = {observer: {mode: next(rows) for mode in MODES} for observer in READOUTS}
                visit["contrasts"] = compare(visit)
                phases[line].append(visit)
            current = [phases[line][-1] for phases in aa_phases.values()]
            contrasts = group_contrasts(*current)
            if version == 8:
                contrasts["matched_current"] = same_cursor(*current)
            paired[line].append(contrasts)
    return dict(version=version, failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37], warmup=warm,
                aa_phases=aa_phases, aa0_minus_aa1=paired)


def functional_issues(data):
    if (data["failed"], data["attempted"], data["complete"]) != (0, TRIALS, TRIALS):
        return [f"Setup {data['failed']:#x}, {data['complete']}/{TRIALS} completed"]
    problems = [
        f"{aa}: {problem}"
        for aa, control in AA_CONTROLS.items()
        for problem in retained_issues(
            dict(data, phases=data["aa_phases"][aa], attempted=TRIALS_PER_AA, complete=TRIALS_PER_AA),
            measured_control=control,
        )
    ]
    if data["version"] == 8:
        problems += cursor_issues(data)
    return problems


def cursor_issues(data):
    problems = []
    if [data[k] for k in ("start", "end", "texture", "color", "depth", "scanout")] != [
        0x23000, 0x275f0, 0x2b000, 0x2b820, 0x3c020, 0x4c800,
    ]:
        problems.append("Changed physical placement")
    for aa, line, index, observer, mode in product(AA_CONTROLS, LINES, range(VISITS), READOUTS, MODES):
        row = data["aa_phases"][aa][line][index][observer][mode]
        label = f"{aa} VI {line} visit {index + 1} {mode} {observer}"
        for window, samples in row["cursor_windows"].items():
            if samples and observer != "mi_and_current":
                problems.append(f"{label}: unexpected cursor window")
                continue
            previous_offset = window - 8
            for s in samples:
                first, below = s["first"], s["below"]
                if (not window <= s["offset"] < window + WINDOW_BYTES
                        or s["offset"] <= previous_offset or s["offset"] & 7
                        or below["current"] >= first["current"]
                        or not below["count"][0] <= below["count"][1] <= first["count"][0]
                        <= first["count"][1] <= s["checked_at"]
                        or not first["current"] <= s["confirmed_current"] <= data["end"]):
                    problems.append(f"{label}: invalid cursor sample in window {window}")
                    break
                previous_offset = s["offset"]
    return problems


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
            if data["version"] == 8:
                for window, offset in zip(WINDOW_OFFSETS, MATCHED_OFFSETS, strict=True):
                    label = f"VI {line} visit {index + 1} CURRENT+{offset}"
                    matched = visit["matched_current"][window].get(offset)
                    if matched is None:
                        problems.append(f"{label}: missing confirmed cursor with MI.DP clear")
                        continue
                    for key in ("aa0_visible_minus_blank", "aa1_visible_minus_blank", "aa0_minus_aa1_visibility"):
                        if matched[key][0] <= 0:
                            problems.append(f"{label}: {key} {matched[key]}, expected positive contrast")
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
        if data["version"] == 8:
            windows = {}
            for offset in WINDOW_OFFSETS:
                matches = [s for row in visits for s in row["matched_current"][offset].values()]
                windows[offset] = dict(matches_by_visit=[list(row["matched_current"][offset]) for row in visits],
                                       intervals={key: union([r[key] for r in matches]) for key in matches[0]}
                                       if matches else {})
            paired[line]["matched_current"] = windows
    problems = functional_issues(data)
    return dict(
        version=data["version"], complete=data["complete"], functional_issues=problems,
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
