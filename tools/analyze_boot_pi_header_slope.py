#!/usr/bin/env python3
"""Compare boot timelines for a baseline-bracketed #1355 header-only cohort."""

import argparse
from fractions import Fraction
from hashlib import sha256
import json
from pathlib import Path

from analyze_boot_divider import as_phase
from capture_boot_pi_header_slope import ARMS
from check_boot_application_budget import fit_budget
from check_boot_preclear import analyze, check
from scope_mailbox import decode

# The independent NTSC #174 reference in docs/qualification/boot.md
# selects the nominal 1,972-Count period and excludes whole-line aliases
# in the widely spaced training groups. Refit rate and epoch on each boot.
PERIOD = (Fraction("1971.96879"), Fraction("1972.02418"))
NATIVE_BUILDS = ("a498", "m502")
SINGLE_COUNT = 2 * 1008 * 24 // 2


def epoch(packet):
    divider = packet["divider"]
    offset = packet["timeline"]["count_write_offset"]
    origin = Fraction(sum(divider["anchor"][:2]), 2)
    fits = []
    for rotation, ordinals, _, held_out in fit_budget(packet, PERIOD, True):
        for region in held_out:
            projected = [(origin + e + o, p) for p, e in region for o in offset]
            nearest = {round(value / p) for value, p in projected}
            signed = None
            if len(nearest) == 1:
                cycles, = nearest
                residuals = [value - cycles * p for value, p in projected]
                signed = [min(residuals), max(residuals)]
            fits.append({
                "rotation": rotation, "ordinals": ordinals,
                "period_count": [min(p for p, _ in region), max(p for p, _ in region)],
                "count_zero_phase": as_phase(region, origin, offset),
                "signed_epoch": signed,
                "vertices": [[str(p), str(e)] for p, e in region],
            })
    return fits


def timeline(packet):
    trace = packet["timeline"]
    pre = dict(trace["pre_reset_unwrapped"])
    post = dict(trace["post_reset"])
    first_to_reset = pre["reset_before"] - pre["first"]
    reset_to_calibration = post["calibration_begin"] - post["reset_after"]
    return {
        "first": pre["first"],
        "first_to_prepare": pre["prepare_done"] - pre["first"],
        "first_to_reset": first_to_reset,
        "reset_to_calibration": reset_to_calibration,
        "first_to_calibration": [first_to_reset + bridge + reset_to_calibration for bridge in trace["reset_bridge_count"]],
        "calibration": post["calibration_end"] - post["calibration_begin"],
        "stage2_offer_to_drain": packet["stage2"]["drained"] - packet["stage2"]["before"],
        "final_pi_offer_to_drain": packet["pi"][-1]["drained"] - packet["pi"][-1]["before"],
        "pre_reset": trace["pre_reset"], "reset": packet["divider"]["reset"],
        "calibration_stamps": packet["divider"]["calibration"], "post_reset": trace["post_reset"],
        "reset_bridge": trace["reset_bridge_count"],
    }


def capture(directory):
    receipt = json.loads((directory / "receipt.json").read_text())
    mailbox = (directory / "mailbox.bin").read_bytes()
    info, raw = decode(mailbox)
    arm = receipt["arm"]
    if (receipt["header"] != ARMS[arm].hex() or receipt["cart_readback_sha256"] != receipt["rom"]
            or info != receipt["mailbox"] or info["parameter"] != 0x24 or raw != (directory / "raw.bin").read_bytes()
            or sha256(raw).hexdigest() != receipt["packet_sha256"]):
        raise ValueError(f"Receipt does not match the header, delivered ROM or BCD1 packet in {directory}")
    packet = analyze(mailbox)
    check(packet)
    return {"arm": arm, "path": directory.name, "receipt": receipt, "timeline": timeline(packet), "clock": epoch(packet)}


def native_timelines(directory, by_arm):
    points = {}
    for engine in NATIVE_BUILDS:
        for arm in ARMS:
            stem = directory / f"{engine}_{arm}"
            data = stem.with_suffix(".bin").read_bytes()
            receipt = json.loads(stem.with_suffix(".json").read_text())
            if (receipt["rom"] != by_arm[arm]["receipt"]["rom"] or receipt["seed"] != by_arm[arm]["receipt"]["seed"]
                    or receipt["raw"] != sha256(data).hexdigest()):
                raise ValueError(f"Archived {stem.name} receipt does not match the console inputs")
            packet = analyze(data)
            points.setdefault(engine, {})[arm] = {"timeline": timeline(packet), "clock": epoch(packet)}
    return points


def compare(items, native=None):
    arms = [item["arm"] for item in items]
    if arms[:1] != ["base"] or arms[-1:] != ["base"] or set(arms[1:-1]) != set(ARMS) - {"base"} or len(arms) != 6:
        raise ValueError("Use two baseline boots bracketing one visit to each alternative header")
    if any(len({item["receipt"][key] for item in items}) != 1
           for key in ("template", "seed", "addressed_sha256", "receiver")):
        raise ValueError("All visits must match the ROM template, EEPROM seed, request and receiver")
    by_arm = {item["arm"]: item for item in items}
    reference = native_timelines(native, by_arm) if native else {}
    summaries = []
    for base in (items[0], items[-1]):
        contrasts = {}
        for item in items[1:-1]:
            arm, stamps, initial = item["arm"], item["timeline"], base["timeline"]
            delta = {key: stamps[key] - initial[key] for key, value in stamps.items() if isinstance(value, int)}
            delta["first_to_calibration"] = [stamps["first_to_calibration"][0] - initial["first_to_calibration"][1],
                                             stamps["first_to_calibration"][1] - initial["first_to_calibration"][0]]
            model = {"lat": SINGLE_COUNT, "pwd": SINGLE_COUNT, "both": 2 * SINGLE_COUNT}.get(arm)
            residuals = {engine: delta["first"] - (points[arm]["timeline"]["first"] - points["base"]["timeline"]["first"])
                         for engine, points in reference.items()}
            epoch_changes = [
                [active["signed_epoch"][0] - control["signed_epoch"][1],
                 active["signed_epoch"][1] - control["signed_epoch"][0]]
                for active in item["clock"] for control in base["clock"]
                if active["signed_epoch"] is not None and control["signed_epoch"] is not None
            ]
            contrasts[arm] = {"delta_count": delta, "two_copy_prediction": model,
                              "slope_residual": delta["first"] - model if model is not None else None,
                              "native_residual_change": residuals, "signed_epoch_change": epoch_changes}
        shifts = {arm: result["delta_count"]["first"] for arm, result in contrasts.items()}
        summaries.append({"baseline": base["path"], "contrasts": contrasts,
                          "lat_minus_pwd": shifts["lat"] - shifts["pwd"],
                          "interaction": shifts["both"] - shifts["lat"] - shifts["pwd"]})
    return {"captures": items, "baseline_change": items[-1]["timeline"]["first"] - items[0]["timeline"]["first"],
            "comparisons": summaries, "native": reference}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs=6, type=Path)
    parser.add_argument("--native", type=Path, help="Verified a498/m502 phase502 packet directory")
    args = parser.parse_args()
    try:
        print(json.dumps(compare([capture(path) for path in args.captures], args.native), indent=2, default=float))
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
