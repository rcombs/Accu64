#!/usr/bin/env python3
"""Compare reciprocal continuous-Count boots with a header-only LAT change."""

import argparse
from fractions import Fraction
from functools import reduce
from hashlib import sha256
from itertools import product
import json
from pathlib import Path

from analyze_boot_divider import as_phase
from analyze_boot_joint_phase import clock_intersection, compare, independent_bank_fit
from analyze_boot_pi_header_slope import timeline
from capture_boot_pi_header_slope import ARMS, CONTINUOUS_SCOPE, image
from check_boot_preclear import analyze
from check_si_boot_phase import CLOCKS
from scope_mailbox import decode

# The #1355 PI header slope uses two 0xfc0-byte cartridge copies.
# A LAT increment of 16 PI clocks per word is 24 CPU clocks. Keep the
# two contributions separate because the second copy follows the serial
# prefix of interest. These are modeled corrections, not observed taps.
COPY_WORDS = 0xfc0 // 4
COPY_CPU_CLOCKS = COPY_WORDS * 16 * 3 // 2
HELD_BANK_SPAN = 32768


def receipt(directory, arm, mode, template, common):
    record = json.loads((directory / "receipt.json").read_text())
    expected = {
        "mode": mode,
        "arm": arm,
        "header": ARMS[arm].hex(),
        "template": sha256(template).hexdigest(),
        "rom": sha256(image(template, arm, mode == "cold", CONTINUOUS_SCOPE)).hexdigest(),
        **common,
    }
    if any(record[key] != value for key, value in expected.items()) or record["cart_readback_sha256"] != record["rom"]:
        raise ValueError(f"Delivered image or common setup mismatch in {directory}")
    return record


def verify_entry(directory, arm, template, common):
    record = receipt(directory, arm, "entry", template, common)
    domain = dict(lat=ARMS[arm][3], pwd=0x12, pgs=7, rls=3)
    if not record["pi_matches_header"] or record["pi_domain1"] != domain:
        raise ValueError(f"PI timing was not retained at ELF entry in {directory}")
    return record


def bank_epochs(packet):
    origin, fits = independent_bank_fit(packet)
    epochs = []
    for fit in fits:
        rotation = fit["rotation"]
        for polygon in fit["joint_polygons"]:
            region = [tuple(map(Fraction, vertex)) for vertex in polygon]
            epochs.append(dict(
                bank_response_rotation=rotation,
                rcp_phase_zero_cpu_clock_residue=None if rotation is None else (-rotation) % 3,
                late_anchor_ordinal=fit["late_anchor_ordinal"],
                period_count=[min(p for p, _ in region), max(p for p, _ in region)],
                next_bank_edge_from_count_zero=as_phase(region, origin, (0, 0)),
                vertices=region,
            ))
    return epochs


def slots(first_clocks, residues, copy_correction):
    # Form each result from an independently inferred SBP1 grid and a
    # retained first Count half. A shift of either nominal copy is a
    # whole number of serial periods. Leave any fractional residual.
    return [
        dict(first_half=half, serial_residue=residue, slot=period, clocks_after_edge=age)
        for half, clock in enumerate(first_clocks)
        for residue in residues
        for period, age in [divmod(clock - copy_correction - residue, CLOCKS)]
    ]


def capture(directory, arm, template, common, held_bank_span=None):
    record = receipt(directory, arm, "cold", template, common)
    mailbox = directory / "mailbox.bin"
    data = mailbox.read_bytes()
    header, raw = decode(data)
    if (header != record["mailbox"] or (header["id"], header["parameter"]) != CONTINUOUS_SCOPE
            or header["result"] != [1, 0, 0, 0] or raw != (directory / "raw.bin").read_bytes()
            or sha256(raw).hexdigest() != record["packet_sha256"]):
        raise ValueError(f"Missing or invalid continuous BCD1 capture in {directory}")
    packet = analyze(data, held_bank_span=held_bank_span)
    boot = compare(mailbox, packet, require_shaped=held_bank_span is None)
    if not boot.get("continuous_count") or boot["old_minus_new_epoch_cpu_clocks"] != [0, 0]:
        raise ValueError(f"Count continuity not established in {directory}")
    clocks, residues = boot["first_cpu_clocks"], boot["serial_old_cpu_residues"]
    copy = COPY_CPU_CLOCKS if arm == "lat" else 0
    pi = timeline(packet)
    pi["first_to_count_slot"] = pi.pop("first_to_reset")
    pi["count_slot_to_calibration"] = pi.pop("reset_to_calibration")
    headers = packet["phdr"]
    pi["header_dma_offer_to_drain"] = headers["drained"] - headers["before"]
    return dict(boot, path=directory.name, receipt=record, bank_epochs=bank_epochs(packet),
                bank_spans=[packet["preclear"]["span"], packet["divider"]["span"]],
                pi_timeline=pi,
                first_slots=slots(clocks, residues, 0),
                first_slots_removing_second_copy=slots(clocks, residues, copy),
                first_slots_removing_both_copies=slots(clocks, residues, 2 * copy))


def contrast(base, lat):
    clocks = sorted({later - earlier for earlier, later in product(base["first_cpu_clocks"], lat["first_cpu_clocks"])})
    b, t = base["pi_timeline"], lat["pi_timeline"]
    epoch_deltas = {
        key: t[key] - b[key] for key in (
            "first_to_count_slot", "count_slot_to_calibration", "stage2_offer_to_drain",
            "header_dma_offer_to_drain", "final_pi_offer_to_drain",
        )
    }
    return dict(
        base=base["path"], lat=lat["path"],
        first_change_cpu_clocks=clocks,
        first_change_without_second_copy_cpu_clocks=[c - COPY_CPU_CLOCKS for c in clocks],
        first_change_without_both_copies_cpu_clocks=[c - 2 * COPY_CPU_CLOCKS for c in clocks],
        same_boot_timing_contrast_count=epoch_deltas,
        slots_without_second_copy=sorted({a["slot"] - b["slot"] for a, b in product(
            lat["first_slots_removing_second_copy"], base["first_slots"])}),
        slots_without_both_copies=sorted({a["slot"] - b["slot"] for a, b in product(
            lat["first_slots_removing_both_copies"], base["first_slots"])}),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("template", type=Path, help="unselected continuous BCD1 diagnostic")
    parser.add_argument("request", type=Path, help="archived addressed request revision")
    parser.add_argument("seed", type=Path, help="archived neutral EEPROM")
    parser.add_argument("visits", nargs=4, type=Path, metavar="VISIT", help="base, LAT, LAT, base")
    parser.add_argument("--entry", nargs=2, type=Path, metavar=("BASE", "LAT"), required=True)
    parser.add_argument("--long-held-bank", action="store_true",
                        help="use the archived companion's 32768-period late BANK groups")
    args = parser.parse_args()
    try:
        template = args.template.read_bytes()
        common = {
            "seed": sha256(args.seed.read_bytes()).hexdigest(),
            "addressed_sha256": sha256(args.request.read_bytes()).hexdigest(),
            "boot": "SummerCart64 ROM-direct NTSC Expansion Pak",
            "receiver": "JY:STATE 900 900 900 900",
        }
        entries = [verify_entry(path, arm, template, common)
                   for path, arm in zip(args.entry, ("base", "lat"), strict=True)]
        span = HELD_BANK_SPAN if args.long_held_bank else None
        boots = [capture(path, arm, template, common, span)
                 for path, arm in zip(args.visits, ("base", "lat", "lat", "base"), strict=True)]
        print(json.dumps(dict(
            model=dict(serial_period_cpu_clocks=CLOCKS, words_per_copy=COPY_WORDS,
                       added_cpu_clocks_per_copy=COPY_CPU_CLOCKS),
            entries=entries, boots=boots,
            cohort_contrasts=[contrast(boots[0], boots[1]), contrast(boots[3], boots[2])],
            common_rates={model: reduce(clock_intersection, (
                boot[f"bank_{model}_effective_video_hz"] for boot in boots))
                for model in ("only", "response_shaped")},
        ), indent=2, default=str))
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
