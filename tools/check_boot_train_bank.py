#!/usr/bin/env python3
"""Compare halted-IMEM Count taps with independent post-enable references."""

import argparse
from collections import Counter
from fractions import Fraction
from functools import partial
from itertools import pairwise
import json
from pathlib import Path

from analyze_boot_divider import BANK as BANK_MASK, box, constrain
from check_boot_horizontal_epoch import ACTIVE, PERIOD, exact_samples, fit_groups, observations
from check_boot_local_horizontal import bank_fit, bank_samples
from check_boot_preenable_train import COLD_BYTES, TAPS, TRAIN_BYTES, decode_cold, fit_responses, response_clusters
from check_boot_thermal import BANK, decode_bank, decode_thermal, edge_bounds, strip_bounds
from check_pi_read_admission import passing_result

PROFILES = (0x4B, 0x4C)
CALIBRATION_BYTES = TRAIN_BYTES + COLD_BYTES + 2 * BANK.size
BASE_TAPS = tuple(45 + 15 * i for i in range(TAPS))
# All edge arithmetic is in half CPU clocks (four per Count). The
# offsets below express the proposed d = nominal tap - physical edge.
RESPONSE_WINDOWS = (
    (34, 37, 3, 0), (37, 40, 0, 1), (55, 58, 3, 1), (58, 61, 3, 0), (61, 64, 0, 1),
)


def decode_calibration(raw):
    if len(raw) != CALIBRATION_BYTES:
        raise ValueError("Invalid BHT1 calibration appendix size")
    train = partial(decode_cold, profiles=PROFILES)
    result = decode_thermal(raw[:TRAIN_BYTES], 2, PROFILES, train)
    result["replay"] = train(raw[TRAIN_BYTES:TRAIN_BYTES + COLD_BYTES], result["profile"] == PROFILES[1])
    result["bank"] = [decode_bank(raw, TRAIN_BYTES + COLD_BYTES + i * BANK.size) for i in range(2)]
    return result


def validate(packet, trace):
    if (packet["flags"] or packet["divider"]["failed"] or trace["flags"] or trace["count"] != 2 or
            any(w["flags"] for w in trace["windows"]) or
            packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError("Boot or reference acquisition guard failed")
    early, replay = trace["early"], trace["replay"]
    if early["pcs"] != replay["pcs"] or early["refine_pitch"] != replay["refine_pitch"]:
        raise ValueError("Replay changed the timed body layout")
    for t in (early, replay):
        rows = t["rows"]
        if (t["flags"] or len(rows) != t["expected_count"] or
                not t["begin"] < rows[0]["launch"] < rows[-1]["close"] < t["end"] or
                any(not r["goal"] <= r["launch"] < r["taps"][0] < r["taps"][-1] < r["close"] for r in rows) or
                any(a["close"] >= b["launch"] for a, b in pairwise(rows))):
            raise ValueError("Incomplete or unordered train")


def reference_regions(trace):
    leading, trailing = trace["bank"]
    base = 2 * (leading["anchor"][0] + leading["anchor"][1])
    samples = [sample for cut in (leading, trailing) for sample in bank_samples(cut, base)]
    families = {
        "bank_raw": [(polygon, (), ()) for polygon in bank_fit(samples, base, None)],
        "bank_shaped": [(polygon, (), (rotation,)) for rotation in range(3)
                        for polygon in bank_fit(samples, base, rotation)],
    }
    try:
        sp = [exact_samples(observations(window)[:ACTIVE]) for window in trace["windows"]]
        shared = fit_groups(sp)["frozen_first_two"]
        spa_base = sp[0][0]
        spa = [(p["drift_and_phase"], p["open_lower_bounds"], p["group_lines"]) for p in shared]
        aligned = [sample for cut in (leading, trailing) for sample in bank_samples(cut, spa_base)]
        joint = [(fit, opens, (*aliases, rotation)) for polygon, opens, aliases in spa for rotation in range(3)
                 for fit in bank_fit(aligned, spa_base, rotation, [polygon])
                 if all(any(drift * line + phase > bound for drift, phase in fit) for line, bound in opens)]
        return {"BANK": (base, families), "SPA1": (spa_base, {"spa1": spa, "spa1_and_bank_shaped": joint})}, None
    except ValueError as error:
        return {"BANK": (base, families)}, str(error)


def observed_taps(row):
    return tuple(t - row["launch"] for t in row["taps"])


def launch_residues(rows):
    """All residues consistent with a common (but unknown) CPU return slot."""
    return tuple(r for r in range(3) if
                 all((r - 2 * row["launch"]) % 3 in (0, 1) for row in rows))


def response_pieces(row, half):
    """The full outcome partitions the edge axis into (low, high] cells."""
    launch = 4 * row["launch"] + 2 * half
    right = None
    for i in range(TAPS - 1, 0, -1):
        # Visit intervals in decreasing edge order. No two tap windows overlap.
        x = launch + 4 * BASE_TAPS[i]
        for low, high, hold, extra in RESPONSE_WINDOWS:
            yield (x - low, right, BASE_TAPS)
            outcome = (*BASE_TAPS[:i], BASE_TAPS[i] + (half + hold + extra) // 2,
                       *(t + (half + hold) // 2 for t in BASE_TAPS[i + 1:]))
            yield (x - high, x - low, outcome)
            right = x - high
    yield (None, right, BASE_TAPS)


def outcome_cells(row, residue, matches):
    actual = observed_taps(row)
    halves = (0, 1) if residue is None else ((residue - 2 * row["launch"]) % 3,)
    ordered = sorted(((lo, hi) for half in halves for lo, hi, result in response_pieces(row, half)
                      if (result == actual) == matches and lo != hi),
                     key=lambda cell: float("-inf") if cell[0] is None else cell[0])
    merged = []
    for lo, hi in ordered:
        if merged:
            left, right = merged[-1]
            if right is None:
                break
            if lo is None or lo <= right:
                merged[-1] = left, None if hi is None else max(right, hi)
                continue
        merged.append((lo, hi))
    return merged


def edge_line(row, base):
    middle = 4 * row["launch"] + 2 * (BASE_TAPS[0] + BASE_TAPS[-1])
    return round(Fraction(middle - base, PERIOD))


def trim(region, line, nominal, lo, hi):
    polygon, opens, aliases = region
    floor = None if lo is None else lo - nominal
    ceiling = None if hi is None else hi - nominal
    cropped = constrain(polygon, line, floor, ceiling)
    if not cropped:
        return None
    if floor is not None and any(drift * line + phase <= floor for drift, phase in polygon):
        opens = (*opens, (line, floor))
    if all(any(drift * n + phase > bound for drift, phase in cropped) for n, bound in opens):
        return cropped, opens, aliases


def visit_regions(regions, line, base, cells):
    nominal = base + line * PERIOD
    return list(dict.fromkeys((tuple(p), tuple(o), tuple(a)) for region in regions for lo, hi in cells
                              if (result := trim(region, line, nominal, lo, hi))
                              for p, o, a in (result,)))


def overlapping(cells, low, high):
    return [(lo, hi) for lo, hi in cells if (lo is None or lo < high) and (hi is None or low <= hi)]


def assess(rows, base, regions, residue):
    surviving = regions
    visits = []
    # Reduce the free fit with localized alterations before clipping all
    # quiet intervals. The visit order in the packet stays unchanged.
    for row in sorted(rows, key=lambda r: observed_taps(r) == BASE_TAPS):
        line = edge_line(row, base)
        actual = observed_taps(row)
        altered = actual != BASE_TAPS
        if actual[0] != BASE_TAPS[0]:
            visits.append(dict(visit=row["index"], line=line, altered=True, match="entry unmodeled"))
            continue
        lo, hi = strip_bounds(value for polygon, _, _ in regions
                              for value in edge_bounds(polygon, base, line))
        # The neighboring lines cannot enter this body's response
        # interval anywhere inside the declared reference regions.
        first, last = 4 * (row["launch"] + BASE_TAPS[1] - 16), 4 * (row["launch"] + BASE_TAPS[-1])
        if hi - (PERIOD - 1) >= first or lo + (PERIOD - 1) <= last:
            raise ValueError("The reference admits another line inside the train aperture")
        matching = overlapping(outcome_cells(row, residue, True), lo, hi)
        differing = overlapping(outcome_cells(row, residue, False), lo, hi)
        agrees = visit_regions(regions, line, base, matching)
        differs = visit_regions(regions, line, base, differing)
        match = "contradiction" if not agrees else "possible" if differs else "forced"
        surviving = visit_regions(surviving, line, base, matching)
        visits.append(dict(visit=row["index"], line=line, altered=altered, match=match,
                           edge_count=(lo / 4, hi / 4), width_count=(hi - lo) / 4))
    visits.sort(key=lambda visit: visit["visit"])
    return dict(residue=residue, altered=Counter(v["match"] for v in visits if v["altered"]),
                quiet=Counter(v["match"] for v in visits if not v["altered"]), visits=visits,
                joint_aliases=[dict(polygon=p, strict_lower_bounds=o, reference_alias=a)
                               for p, o, a in surviving])


def bank_edge_coverage(trace, rows):
    base = 2 * (trace["bank"][0]["anchor"][0] + trace["bank"][0]["anchor"][1])
    # The far markers bracket one edge without touching its dense
    # read aperture. A mismatch across the two cuts leaves both
    # assignments of rising/falling to the interpolated line ordinals.
    labels = [sorted({int(bool(row["confirmed"] & BANK_MASK)) ^ (line & 1)
                      for line, row in bank_samples(cut, base) if row["index"] < 3 and not row["suppressed"]})
              for cut in trace["bank"]]
    cohorts = Counter()
    residues = launch_residues(rows)
    for row in rows:
        parity = edge_line(row, base) & 1
        half = (residues[0] - 2 * row["launch"]) % 3 if len(residues) == 1 else "unknown"
        outcome = "quiet" if observed_taps(row) == BASE_TAPS else "altered"
        cohorts[f"line parity {parity}, half {half}, {outcome}"] += 1
    return dict(odd_line_rises_by_bracket=[[not label for label in cut] for cut in labels], cohorts=cohorts)


def analyze(packet):
    trace = packet["train_bank_calibration"]
    validate(packet, trace)
    sources, reference_error = reference_regions(trace)
    replay = trace["replay"]["rows"]
    post_residues = launch_residues(replay)
    post = {name: dict(base_half_cpu=base, reference_regions=regions,
                       shape=[assess(replay, base, regions, residue) for residue in (*post_residues, None)])
            for base, families in sources.values() for name, regions in families.items() if regions}
    for base, families in sources.values():
        for name, regions in families.items():
            if not regions:
                post[name] = dict(unresolved="No common linear edge under this reference model")
    early = trace["early"]["rows"]
    positive = [c for c in response_clusters(early)["clusters"] if c["net"] > 0]
    coarse = fit_responses(positive)
    if coarse["base"] is not None:
        line_4500 = 4500 - round(Fraction(coarse["base"], PERIOD // 4))
        for alias in coarse["aliases"]:
            lo, hi = strip_bounds(coarse["base"] + line_4500 * rate + phase for rate, phase in alias["polygon"])
            alias["line_4500_edge_count"] = (lo, hi)
            alias["line_4500_width_count"] = hi - lo
    early_residues = launch_residues(early)
    pre = []
    if positive:
        base = 4 * positive[0]["bracket"][0]
        initial = [(box((Fraction(-1), Fraction(1)), Fraction(-392), Fraction(392)), (), ())]
        for residue in (*early_residues, None):
            section = assess(early, base, initial, residue)
            # Period and intercept are independent of the post-enable references.
            line_4500 = 4500 - round(Fraction(base, PERIOD))
            for alias in section["joint_aliases"]:
                lo, hi = edge_bounds(alias["polygon"], base, line_4500)
                alias["line_4500_edge_count"] = (lo / 4, hi / 4)
                alias["line_4500_width_count"] = (hi - lo) / 4
                alias["period_count"] = strip_bounds((PERIOD + x) / 4 for x, _ in alias["polygon"])
            pre.append(section)
    return dict(post_residues=post_residues, post_bank_edge_coverage=bank_edge_coverage(trace, replay),
                post=post, spa1_reference_error=reference_error,
                pre_residues=early_residues, pre_coarse=coarse, pre_conditional_shape=pre)


def main():
    from check_boot_application_budget import decode

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Decode even when the acquisition guard failed")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        out = {"calibration": packet["train_bank_calibration"], "flags": packet["flags"],
               "mailbox": packet["mailbox"], "divider": packet["divider"]}
        if not args.raw:
            out["analysis"] = analyze(packet)
        print(json.dumps(out, indent=2, default=str))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
