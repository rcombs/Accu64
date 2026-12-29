#!/usr/bin/env python3
"""Measure local SP-minus-BANK phase without fitting BANK to the SP windows."""

import argparse
from fractions import Fraction
from itertools import product
import json
from pathlib import Path
from struct import Struct

from analyze_boot_divider import GROUP_MARKS, MARKER, box, constrain, decode_marker, raw_bounds, shaped_bounds
from check_boot_horizontal_epoch import (
    ACTIVE, PERIOD, PHASES, STATE, decode_group, decode_state, exact_samples, fit_groups, observations,
)
from check_pi_read_admission import passing_result

LOCAL_BYTES = 9272
HEADER, STAGE, BANK = map(Struct, (">8I", ">3I", ">6I"))


def decode_local(data):
    if len(data) != LOCAL_BYTES:
        raise ValueError("Invalid BLH1 packet size")
    magic, version, profile, flags, pc, runner, pitch, bank_code = HEADER.unpack_from(data)
    if ((magic, version, pc, runner, pitch, bank_code) != (0x424c4831, 1, 0xa4001800, 0x803e2000, 8, 0x803e3400)
            or profile not in (0x43, 0x44)):
        raise ValueError("Invalid BLH1 header")
    stages, offset = [], HEADER.size
    for _ in range(2):
        start, end, bad = STAGE.unpack_from(data, offset)
        offset += STAGE.size
        before = decode_state(data, offset)
        after = decode_state(data, offset + STATE.size)
        offset += 2 * STATE.size
        cuts = []
        for _ in range(2):
            begin, count, *anchor = BANK.unpack_from(data, offset)
            offset += BANK.size
            rows = [decode_marker(i, MARKER.unpack_from(data, offset + i * MARKER.size)) for i in range(GROUP_MARKS)]
            offset += GROUP_MARKS * MARKER.size
            cuts.append(dict(begin=begin, count=count, anchor=anchor, rows=rows))
        sp, offset = decode_group(data, offset)
        stages.append(dict(start=start, end=end, flags=bad, before=before, after=after, bank=cuts, sp=sp))
    return dict(profile=profile, flags=flags, pc=pc, runner=runner, pitch=pitch, bank_code=bank_code, stages=stages)


def bank_samples(cut, base, markers=GROUP_MARKS):
    first = round(Fraction(4 * cut["rows"][0]["opening"][0] - base, PERIOD))
    if cut["count"] != markers or cut["anchor"][1] - cut["anchor"][0] > 128:
        raise ValueError("Invalid BLH1 BANK cut")
    for i, row in enumerate(cut["rows"]):
        line = first + i
        if (row["halves"][0] != 0 or row["halves"][1] not in (0, 1) or
                round(Fraction(4 * row["opening"][0] - base, PERIOD)) != line):
            raise ValueError("Invalid BLH1 BANK marker or ambiguous coarse line")
        yield line, row


def bank_fit(samples, base, rotation, polygons=None):
    if polygons is None:
        polygons = [box((Fraction(-1), Fraction(1)), Fraction(-500), Fraction(500))]
    for line, row in samples:
        if row["suppressed"]:
            continue
        limits = raw_bounds(row, 0) if rotation is None else shaped_bounds(row, 0, rotation)
        nominal = base + line * PERIOD
        edges = [(None if lo is None else 4 * Fraction(lo) - nominal,
                  None if hi is None else 4 * Fraction(hi) - nominal) for lo, hi in limits]
        polygons = [narrow for p in polygons for lo, hi in edges if (narrow := constrain(p, line, lo, hi))]
    return polygons


def joint_bank_fit(cuts, base, sp, rotations):
    polygons = [sp["drift_and_phase"]]
    for samples, offset, rotation in zip(cuts, sp["group_lines"], rotations, strict=True):
        polygons = bank_fit([(line + offset, row) for line, row in samples], base, rotation, polygons)
    return [p for p in polygons
            if all(any(x * line + y > bound for x, y in p) for line, bound in sp["open_lower_bounds"])]


def compare_at(sp_polygons, bank_polygons, line):
    def bounds(points):
        values = [(line * drift + phase) / 4 for drift, phase in points]
        return min(values), max(values)

    result = []
    for i, sp in enumerate(sp_polygons):
        sp_lo, sp_hi = bounds(sp)
        for j, bank in enumerate(bank_polygons):
            bank_lo, bank_hi = bounds(bank)
            signed = sp_lo - bank_hi, sp_hi - bank_lo
            result.append(dict(sp_alias=i, bank_alias=j, sp=(sp_lo, sp_hi), bank=(bank_lo, bank_hi),
                               sp_minus_bank=signed, admits_zero=signed[0] <= 0 <= signed[1]))
    return result


def analyze(packet):
    local = packet["local_horizontal"]
    early, late = local["stages"]
    if (local["flags"] or packet["flags"] or packet["divider"]["failed"] or
            (packet["mailbox"] and not passing_result(packet["mailbox"]["result"])) or
            not packet["divider"]["install"][1] <= early["start"] < early["end"] <= packet["preclear"]["enter"] or
            not packet["observed_end"] <= late["start"] < late["end"] <= packet["handoff"]):
        raise ValueError("BLH1 boot or acquisition guard failed")

    # Freeze all SP results before inspecting the RI marker cuts.
    rows = [observations(stage["sp"]) for stage in local["stages"]]
    samples = [exact_samples(r[:ACTIVE]) for r in rows]
    frozen = [fit_groups([group]) for group in samples]

    comparisons, all_cuts = [], []
    for stage, observed, (base, sp_samples), fit in zip(local["stages"], rows, samples, frozen, strict=True):
        lead, tail = stage["bank"]
        sp = stage["sp"]
        if (stage["flags"] or sp["flags"] or sp["count"] != ACTIVE + PHASES or
                not stage["start"] <= lead["begin"] < lead["anchor"][3] < sp["before"] < sp["after"] <
                tail["begin"] < tail["anchor"][3] <= stage["end"]):
            raise ValueError("BLH1 BANK cuts do not bracket the SP visits")
        before, after = [list(bank_samples(cut, base)) for cut in (lead, tail)]
        all_cuts.append(before + after)
        first, last = min(s[0] for s in sp_samples), max(s[0] for s in sp_samples)
        turns = (first, Fraction(first + last, 2), last)
        sp_polygons = [p["drift_and_phase"] for p in fit["per_group"]]
        aligned = {}
        for name, cut in (("before", before), ("after", after), ("both", before + after)):
            aligned[name] = []
            for rotation in (None, 0, 1, 2):
                fit_ri = bank_fit(cut, base, rotation)
                joint = [
                    dict(sp_alias=i, drift_and_phase=polygon)
                    for i, alias in enumerate(fit["per_group"])
                    for polygon in joint_bank_fit([cut], base, alias, (rotation,))]
                aligned[name].append(dict(rotation=rotation, drift_and_phase=fit_ri,
                                          shared_clock=joint,
                                          signed=[dict(line=n, intervals=compare_at(sp_polygons, fit_ri, n))
                                                  for n in turns]))
        comparisons.append(dict(
            observations=observed, frozen_sp=fit, bank_lines=[(g[0][0], g[-1][0]) for g in (before, after)],
            bank_to_first_sp_count=(min(r["opening"] for r in observed[:ACTIVE]) // 4 - lead["anchor"][3]),
            last_sp_to_bank_count=(tail["rows"][0]["opening"][0] -
                                   max(r["opening"] + 2 * r["clocks"] for r in observed[:ACTIVE]) // 4),
            compare=aligned))
    affine = fit_groups(samples)
    rotations = [(None, None), *product(range(3), repeat=2)]
    affine_shared = [
        dict(sp_alias=i, rotations=r, drift_and_phase=polygon)
        for i, alias in enumerate(affine["frozen_first_two"])
        for r in rotations
        for polygon in joint_bank_fit(all_cuts, affine["base_half_cpu_clocks"], alias, r)]
    return dict(local_comparisons=comparisons, stage_separation_count=late["sp"]["before"] - early["sp"]["before"],
                affine_sp_diagnostic=affine, affine_shared_diagnostic=affine_shared)


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="decode the ledger even if a guard failed")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        result = dict(local=packet["local_horizontal"], divider_failed=packet["divider"]["failed"],
                      preclear=packet["preclear"]["enter"], observed_end=packet["observed_end"],
                      handoff=packet["handoff"])
        if not args.raw:
            result.update(analyze(packet))
        print(json.dumps(result, default=str, indent=2))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
