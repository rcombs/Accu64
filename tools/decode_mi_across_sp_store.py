#!/usr/bin/env python3
"""Decode MIS1 CPU timing, RSP signal brackets, and DMEM calibration visits."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">4s15I")
ROWS = {1: struct.Struct(">39I"), 2: struct.Struct(">42I")}
TARGETS = ("MI_VERSION", "MI_INTR", "VI_WIDTH", "DMEM witness")
ARMS = ("isolated", "sham", "signal", "inert", "calibration")
SENTINEL = 0x97c3b64a
SAMPLE_CADENCE = 6
SAMPLE_TO_PUBLICATION_ALLOWANCE = 12


def delta(then, now):
    return (now - then) & 0xffffffff


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete MIS1 header")
    (magic, version, stride, count, expected, flags, profile, elapsed, code, release,
     prefix_pc, signal_pc, probe_pc, imem, dmem, sample_count) = HEADER.unpack_from(raw)
    row_layout = ROWS.get(version)
    if (magic != b"MIS1" or row_layout is None or stride != row_layout.size or sample_count != 128 or
            len(raw) != HEADER.size + count * stride or count > expected):
        raise ValueError("unsupported MIS1 layout or packet length")

    rows = []
    cells = defaultdict(dict)
    calibration = defaultdict(list)
    for i, words in enumerate(row_layout.iter_unpack(raw[HEADER.size:])):
        (phase, target, cut, prefix, arm, sample, errors, edge, first_bad, bad_value,
         before_sp, after_sp, before_mi, after_mi, begin, end, *rest) = words
        if phase >= 6 or target >= len(TARGETS) or arm >= len(ARMS) or cut > 60 or prefix > 1:
            raise ValueError(f"invalid MIS1 row {i}")
        guard, sig0, stamp = rest[:3], rest[3:7], rest[9:20]
        opened, issued, value = rest[20:23]
        origin_half = delta(stamp[0], stamp[1]) - 1
        close_half = delta(stamp[7], stamp[8]) - 1
        close = 2 * delta(stamp[2], stamp[7]) + close_half - origin_half
        prefix_age = 2 * delta(stamp[2], stamp[6]) + delta(stamp[4], stamp[5]) - 1 - origin_half
        opening = None
        if cut or arm == 1:
            lo = 2 * delta(stamp[2], opened) - origin_half + bool(cut)
            opening = [lo, lo + 1]
        issue = None
        if cut >= 2 or opening is not None and cut <= 1:
            lo = 2 * delta(stamp[2], issued if cut >= 2 else opened) - origin_half
            issue = [lo, lo + 1]
        row = dict(phase=phase, target=TARGETS[target], cut=cut, prefix=prefix, arm=ARMS[arm], sample=sample,
                   flags=errors, edge=edge, sig0_words=sig0, first_bad=first_bad, bad_value=bad_value,
                   sp=[before_sp, after_sp], mi=[before_mi, after_mi], markers=[begin, end], guard=guard,
                   stamps=stamp, value=value, prefix_age=prefix_age, opening=opening, post_store=issue, close=close)
        if version == 2:
            ri_before, ri_after, ri_word = rest[23:26]
            row["refresh"] = dict(edge=[ri_before, ri_after], word=ri_word,
                                  launch_age=delta(ri_after, stamp[2]), end_age=delta(ri_after, stamp[10]))
        rows.append(row)
        if arm < 3:
            cells[phase, target, cut][arm, prefix] = row
        if arm == 4 and not errors:
            calibration[phase, sample].append(row)

    # A single CPU access to the original observer's DMEM slot yields a
    # publication aperture independent of a CPU read of SP_STATUS. Keep
    # both bounds in CPU clocks relative to the release triplet.
    windows = []
    for (phase, sample), observations in calibration.items():
        empty = [r["opening"][0] for r in observations if r["value"] == SENTINEL]
        written = [r["close"] for r in observations if r["value"] != SENTINEL]
        windows.append(dict(phase=phase, sample=sample, last_empty=max(empty, default=None),
                            first_written=min(written, default=None)))

    # Admit an empirical common-launch mapping only when more than one
    # directly bracketed DMEM sample supports the same six-clock cadence.
    # The allowance covers local sampling before the word is observed in
    # DMEM. This model does not turn the CPU witness into a latch stamp.
    origins = {}
    for phase in range(6):
        brackets = [w for w in windows if w["phase"] == phase and
                    w["last_empty"] is not None and w["first_written"] is not None]
        if len(brackets) >= 2:
            lower = max(w["last_empty"] - SAMPLE_CADENCE * w["sample"] for w in brackets)
            upper = min(w["first_written"] - SAMPLE_CADENCE * w["sample"] for w in brackets)
            if lower <= upper:
                origins[phase] = [lower, upper]

    comparisons = []
    for (phase, target, cut), group in cells.items():
        isolated = group.get((0, 0))
        if isolated is None or isolated["flags"]:
            continue
        # At cut zero the isolated path reaches the read from the
        # prefix stamp through eight NOPs and the annulled store.
        idle_open = isolated["opening"] or [isolated["prefix_age"] + 10] * 2
        for prefix in range(2):
            sham, signal = group.get((1, prefix)), group.get((2, prefix))
            if sham is None or signal is None or sham["flags"] or signal["flags"]:
                continue
            opening = signal["opening"] or sham["opening"]
            service = subtract([signal["close"]] * 2, opening)
            idle_service = subtract([isolated["close"]] * 2, idle_open)
            read_phase_delta = subtract(opening, idle_open)
            first = signal["edge"]
            # Do not infer a latch time from the DMEM store. These are
            # outer observations on the same release clock. The earliest
            # possible last-clear sample uses the observer's issue-rate
            # limit of one RSP scalar instruction per RSP clock.
            prior = 1 + (3 * (3 + 3 * (first - 1))) // 2 if first else 0
            later = [w["first_written"] for w in windows if w["phase"] == phase and
                     w["sample"] >= first and w["first_written"] is not None]
            mapped = None
            relation = "unresolved"
            release_hypothesis = subtract([signal["close"]] * 2, idle_service)
            if phase in origins and first:
                lo, hi = origins[phase]
                mapped = [max(prior, lo + SAMPLE_CADENCE * (first - 1) - SAMPLE_TO_PUBLICATION_ALLOWANCE),
                          hi + SAMPLE_CADENCE * first]
                if signal["close"] < mapped[0]:
                    relation = "close before estimated bracket"
                elif signal["close"] > mapped[1]:
                    relation = "close after estimated bracket"
            comparisons.append(dict(phase=phase, target=TARGETS[target], cut=cut, prefix=prefix,
                                    inferred_opening=cut == 0, active_opening=opening, isolated_opening=idle_open,
                                    post_store=signal["post_store"] or sham["post_store"],
                                    opening_delta=read_phase_delta, read_service=service,
                                    service_delta=subtract(service, idle_service),
                                    wait_only_release_hypothesis=release_hypothesis,
                                    close_delta=signal["close"] - isolated["close"], return_close=signal["close"],
                                    first_signal=first, sham_first_signal=sham["edge"],
                                    sample_delta=first - sham["edge"], rsp_bracket=[first - 1, first],
                                    last_clear_issue_floor=prior, later_calibration_close=min(later, default=None),
                                    estimated_signal_bracket=mapped, close_vs_estimate=relation,
                                    wait_only_compatible=None if mapped is None or signal["close"] <= isolated["close"] else
                                    mapped[0] <= release_hypothesis[1] and release_hypothesis[0] <= mapped[1]))

    return dict(version=version, profile=profile, flags=flags, expected=expected, elapsed=elapsed, code=code, release=release,
                prefix_pc=prefix_pc, signal_pc=signal_pc, probe_pc=probe_pc, imem=imem, dmem=dmem,
                rows=rows, calibration=windows, calibration_origins=origins, comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
