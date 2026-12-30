#!/usr/bin/env python3
"""Compare same-loader BCD1 launch budgets without fitting inside the clear."""

import argparse
from fractions import Fraction
import hashlib
import json
from pathlib import Path

from check_boot_application_budget import check, decode, intervals, project, wait_delay
from check_boot_preclear import (
    BANK, PERIOD, compare_landing, describe, fit_clock, freeze_prediction,
)


def half_stamp(pair):
    half = pair[1] - pair[0] - 1
    if half not in (0, 1):
        raise ValueError("Invalid Count half witness")
    return Fraction(2 * pair[0] + half, 2)


def chip_history(packet):
    d = packet["divider"]
    for slot in packet["auto"]["slots"]:
        chip = d["chips"][slot["chip_id"] // 2]
        yield dict(
            inputs={key: slot[key] for key in (
                "chip_id", "manufacturer", "device_type", "manual_steps", "readbacks", "trial")},
            stamps=dict(manual=chip["before"], automatic=slot["start"],
                        last_response=slot["stop_read"], decision=slot["stop"],
                        restore=slot["restore"]["stamps"], end=chip["after"],
                        interior=slot["interior"], next_trial=slot["next_entry"]),
            durations=dict(manual=slot["manual_path_count"], automatic=slot["automatic_path_count"],
                           through_last_response=slot["stop_read"] - slot["start"],
                           decision=slot["stop_decision"],
                           after_decision=chip["after"] - slot["stop"]),
        )


def read_launch(packet):
    """Collect stamps and an input key, independent of all observed stop times."""
    d = packet["divider"]
    time = intervals(packet)
    chips = list(chip_history(packet))
    transfers = [
        (name, packet[name] if isinstance(packet[name], list) else [packet[name]])
        for name in ("sp", "stage2", "phdr", "pi", "cleanup")
    ]
    schedule = {name: [[row[key] for key in ("dram", "device", "bytes")] for row in rows]
                for name, rows in transfers}
    stamps = dict(time["post_reset"])
    stamps.update(first_trial=chips[0]["stamps"]["manual"], wait_open=half_stamp(packet["wait"][:2]),
                  wait_close=half_stamp(packet["wait"][2:]))
    stages = (
        "reset_after", "compare_after_reset", "calibration_begin", "first_trial", "calibration_end",
        "refresh_enable", "copy_begin", "copy_end", "clear_entry", "clear_first_offer", "clear_drained",
        "stage2_offer", "stage2_drained", "stage2_entry", "transport_start", "transport_end",
        "stage3_enter", "stage3_drained", "wait_open",
    )
    durations = {end: stamps[end] - stamps[start] for start, end in zip(stages, stages[1:])}
    chip_duration = sum(chip["stamps"]["end"] - chip["stamps"]["manual"] for chip in chips)
    return dict(chips=chips, schedule=schedule, transfers=dict(transfers), stamps=stamps, stages=durations,
                unassigned_calibration=durations["calibration_end"] - chip_duration,
                reset=d["reset"], reset_offset=time["count_write_offset_detail"],
                continuous_count=bool(packet.get("continuous_count")),
                wait=packet["wait"], programmed_wait=wait_delay(packet["profile"]),
                cache_drain=packet.get("cache_drain"), vi=packet["vi"],
                rising_anchor=d["anchor"], first_runway_read=d["markers"][0],
                first_runway_bank_after=bool(d["markers"][0]["confirmed"] & BANK))


def signed(actual, reference):
    return {key: actual[key] - reference[key] for key in actual}


def compare_paths(target, reference):
    """Keep exact per-chip matches distinct from equal iteration counts."""
    comparisons = []
    reference_chips = {chip["inputs"]["chip_id"]: chip for chip in reference["chips"]}
    for chip in target["chips"]:
        inputs = chip["inputs"]
        prior = reference_chips.get(inputs["chip_id"])
        if prior is None:
            continue
        prior_inputs = prior["inputs"]
        a, b = inputs["trial"], prior_inputs["trial"]
        comparable = inputs["device_type"] == prior_inputs["device_type"]
        if comparable and (a["manual_trials"], a["auto_trials"]) == (b["manual_trials"], b["auto_trials"]):
            comparisons.append(dict(chip=inputs["chip_id"], exact=inputs == prior_inputs,
                                    count=[a["manual_trials"], a["auto_trials"]],
                                    manual_match=inputs["manual_steps"] == prior_inputs["manual_steps"],
                                    automatic_match=(a["weighted_target"] == b["weighted_target"]
                                                     and inputs["readbacks"] == prior_inputs["readbacks"]),
                                    delta=signed(chip["durations"], prior["durations"])))
    same_schedule = (target["schedule"] == reference["schedule"] and
                     target["continuous_count"] == reference["continuous_count"])
    same_path = (len(comparisons) == len(target["chips"]) == len(reference["chips"])
                 and all(chip["exact"] for chip in comparisons))
    # Predict the opening using another boot's elapsed time only. Report the
    # reference even when path mismatch means it cannot serve as a forecast.
    delta = dict(comparisons=comparisons, same_schedule=same_schedule, same_path=same_path)
    if same_schedule:
        delta["stages"] = signed(target["stages"], reference["stages"])
        stamps = reference["stamps"]
        elapsed = stamps["wait_open"] - stamps["refresh_enable"]
        delta["opening_given_enable"] = target["stamps"]["refresh_enable"] + elapsed
    if same_schedule and same_path:
        s = reference["stamps"]
        delta["predicted_wait_open"] = target["stamps"]["reset_after"] + s["wait_open"] - s["reset_after"]
    return delta


def predict_after_clear(packet, wait_open):
    """Freeze the early clock and fixed post-opening tail, with no late inputs."""
    return freeze_prediction(packet["preclear"], wait_open, wait_delay(packet["profile"]))


def check_held_out(packet, forecast):
    late = packet["divider"]
    land = packet["preclear"]["wait_landing"]
    observed = half_stamp(land)
    comparison = compare_landing(forecast, late, packet["landing"])
    held_origin, held_fits = fit_clock(late, forecast.period)
    return dict(
        cached_landing_half_pair=land, landing_residual=observed - forecast.target,
        fitted_ordinals={model: sorted({
            c["late_anchor_ordinal"] for c in comparison["comparisons"]
            if (c["rotation"] is None) == raw and c["joint_polygons"]
        }) for model, raw in (("raw", True), ("shaped", False))},
        held_at_observed_landing=[describe(fit, held_origin, observed) for fit in held_fits],
        comparison=comparison,
    )


def analyze(paths):
    records = []
    packets = []
    for path in paths:
        data = path.read_bytes()
        packet = decode(data)
        project(packet, PERIOD)
        check(packet)
        row = read_launch(packet)
        row.update(file=str(path), sha256=hashlib.sha256(data).hexdigest(),
                   profile=packet["mailbox"]["parameter"] if packet["mailbox"] else packet["profile"])
        if "preclear" in packet:
            forecast = predict_after_clear(packet, packet["wait"][:2])
            row["conditional_on_wait_open"] = check_held_out(packet, forecast)
        records.append(row)
        packets.append(packet)
    if len({r["sha256"] for r in records}) != len(records):
        raise ValueError("Duplicate BCD1 packet in cohort")
    for packet, row in zip(packets, records, strict=True):
        row["references"] = {prior["file"]: compare_paths(row, prior) for prior in records if prior is not row}
        for ref in row["references"].values():
            for cut in ("opening_given_enable", "predicted_wait_open"):
                if cut not in ref or "preclear" not in packet:
                    continue
                opening = ref[cut]
                count = int(opening)
                pair = count, count + 1 + int(2 * (opening - count))
                forecast = predict_after_clear(packet, pair)
                observed = half_stamp(packet["preclear"]["wait_landing"])
                ref[cut + "_holdout"] = dict(
                    predicted_landing=forecast.target, landing_residual=observed - forecast.target,
                    frozen=[describe(fit, forecast.origin, forecast.target) for fit in forecast.fits],
                )
    return records


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+", help="independent boots of one loader variant")
    args = parser.parse_args()
    print(json.dumps(analyze(args.packet), default=str, indent=2))


if __name__ == "__main__":
    main()
