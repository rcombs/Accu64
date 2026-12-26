#!/usr/bin/env python3
"""Decode VRS1 issue, register return and independent VI compare witnesses."""

from argparse import ArgumentParser
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import combinations, product
import json
from math import floor
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_vi_publication import difference, point, read, write
from check_vi_reenable import valid_stamps
from ros_slot_fit import compatible_slots
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s75I")
ROW = Struct(">47I")
MARK_LINES = (38, 44, 48, 52)
SHIFTS = range(0, 49, 7)
BANK = 0x10000
LINE_MASK = 0x3fe
TIMED_PORTS = ("neutral", "bank")


def schedule(reverse):
    edges = [
        [("stopped" if (i // 3) % 2 == 0 else "running", 2 * (i % 3) + late,
          960 if i // 6 else 64, late, 0) for i in range(12)]
        for late in (0, 1)
    ]
    cells = [(arm, phase, 64, age, shift)
             for shift, age, phase, arm in product(SHIFTS, range(22, 34), range(6), ("neutral", "bank"))]
    cells += [("control", phase, 64, age, shift)
              for shift, age, phase in product(SHIFTS, (22, 25, 28, 33), range(6))]
    cells += [("neutral", phase, 64, age, 0) for age, phase in product(range(34, 56), range(6))]
    cells += [("neutral", phase, 960, age, 21) for age, phase in product((22, 24, 25, 26, 28, 33), range(6))]
    result = edges[0] + cells + edges[1]
    return result[::-1] if reverse else result


def relative(tick, half, origin):
    return 2 * difference(tick, origin) + half


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated VRS1 header")
    header = HEADER.unpack_from(blob)
    magic, version, profile, stride, count, flags, origin, elapsed = header[:8]
    plan = schedule(profile % 2 == 0)
    if (magic != b"VRS1" or version != 1 or profile not in (9, 10, 11, 12) or stride != ROW.size
            or count > len(plan) or len(blob) != HEADER.size + stride * count
            or header[12] != (2047 if profile < 11 else 3093)
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1234, profile, 0)):
        raise ValueError("invalid VRS1 geometry")
    packet = dict(profile=profile, count=count, expected=len(plan), flags=flags, origin=origin,
                  elapsed=elapsed, horizontal=header[12], mailbox=mailbox,
                  pcs=dict(disable=header[9], parked_read=header[10], enable=header[11],
                           code=header[69], first_read=header[70], confirmed_control=header[71]),
                  saved=header[13:27], armed=header[27:41], restored=header[55:69],
                  busy=header[72:74], mi_mask=header[74:76], rows=[])
    for i, words in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        arm, requested, stop_age, age, shift = plan[i]
        raw = words[:25]
        row = dict(index=i, arm=arm, requested_phase=requested, stop_age=stop_age, nominal_age=age,
                   target_shift_count=shift, edge=raw[:2], disable_close=raw[2], parked=raw[3],
                   current=read(raw[10:17], origin),
                   control=dict(open=raw[17], close=raw[18], value=raw[19],
                                open_half=raw[20] & 1, close_half=raw[20] >> 1),
                   late=point(raw[21:24]), flags=raw[24], disable=write(words[25:29], origin))
        packet["rows"].append(row)
        if arm in ("stopped", "running"):
            continue
        if not valid_stamps(raw[4:10]) or not valid_stamps(raw[10:16]) or raw[20] >= 4:
            continue
        row["offer"] = offer = read((*raw[4:10], 2), origin)
        row["bank_before"] = words[29:32]
        row["bank_after"] = words[32:35]
        if arm == "control":
            start, value, close = row.pop("bank_before")
            row["control_before_enable"] = dict(lo=start, hi=close, value=value)
        row["markers"] = markers = []
        for segment, step in enumerate(MARK_LINES):
            start = 35 + segment * 3
            lo, hi, halves = words[start:start + 3]
            # Cause is sampled one instruction after the first Count.
            # The two Count reads are three CPU clocks apart.
            markers.append(dict(line=step, lo=lo, hi=hi, halves=halves,
                                interval=(relative(lo, halves & 1, origin) + 1,
                                          relative(hi, halves >> 1, origin) + 1)))
        row["write_issue_cpu"] = actual_time(offer, origin, True)
        row["write_close_cpu"] = actual_time(offer, origin, False)
        row["read_issue_cpu"] = actual_time(row["current"], origin, True)
        row["read_close_cpu"] = actual_time(row["current"], origin, False)
        row["read_age_cpu"] = row["read_issue_cpu"] - row["write_issue_cpu"]
        row["return_age_cpu"] = row["read_close_cpu"] - row["write_issue_cpu"]
        row["issue_from_write_close_cpu"] = row["read_issue_cpu"] - row["write_close_cpu"]
        row["disable_issue_cpu"] = relative(words[27], row["disable"]["half"], origin) + 1
        row["write_age_cpu"] = [row["write_issue_cpu"] - relative(row["edge"][1], 1, origin),
                                row["write_issue_cpu"] - relative(row["edge"][0], 0, origin)]
        row["sample_bracket_cpu"] = [row["read_issue_cpu"], row["read_close_cpu"]]
        if arm in TIMED_PORTS:
            row["issue_slot"], row["compatible_strobes"] = register_slots(row)
    return packet


def actual_time(sample, origin, opening):
    if opening:
        return relative(sample["stamp"][2], sample["half"], origin) + 1
    return relative(sample["stamp"][3], sample["close_half"], origin)


def register_slots(row):
    p, q = row["offer"]["phase"] % 3, row["current"]["phase"] % 3
    nearest = (0, 1, -1)
    relative_slot, remainder = divmod(2 * row["read_age_cpu"] + nearest[q] - nearest[p], 3)
    if remainder:
        return None, []
    slot = relative_slot - (p == 2)
    extra = row["current"]["clocks"] - (25 + (q == 1))
    spans = compatible_slots(q, extra, None)
    candidates = []
    for strobe in (22, 23):
        age = 3 * (slot - strobe)
        value = row["current"]["value"]
        if row["arm"] == "bank":
            expected = row["bank_before"][1] ^ (BANK if slot >= strobe else 0)
        else:
            value &= LINE_MASK
            expected = 56 if slot < strobe - 5 else 0
        if value == expected and any((lo is None or lo <= age) and (hi is None or age < hi) for lo, hi in spans):
            candidates.append(strobe)
    return slot, candidates


def rate_bounds(rows, horizontal):
    # LEAP is equal on both lines. Use the nominal period only to bound
    # the search initially. Every rate constraint comes from VI markers.
    nominal = Fraction(3944) if horizontal == 2047 else Fraction(47667, 8)
    low, high = nominal - 1, nominal + 1
    for row in rows:
        for a, b in combinations(row["markers"][:-1], 2):
            span = (b["line"] - a["line"]) // 2
            left, right = a["interval"], b["interval"]
            low = max(low, Fraction(right[0] - left[1], span))
            high = min(high, Fraction(right[1] - left[0], span))
    if low > high:
        raise ValueError("independent training compares have no common line period")
    return low, high


def project(markers, rates, line):
    # Each visit restarts the raster. Fit its own intercept and skip the
    # held-out last marker. The envelope rounds only when displayed.
    first, last = rates
    return (
        max(lo + ((line - marker["line"]) // 2) * (first if line >= marker["line"] else last)
            for marker in markers for lo, _ in (marker["interval"],)),
        min(hi + ((line - marker["line"]) // 2) * (last if line >= marker["line"] else first)
            for marker in markers for _, hi in (marker["interval"],)),
    )


def divider_projection(issue, edge, rates, horizontal):
    # The H total encodes the number of ticks minus one. Correlation
    # between period and intercept can narrow this conservative envelope.
    lows = [(issue - endpoint) * (horizontal + 1) / rate for endpoint, rate in product(edge, rates)]
    lo, hi = min(lows), max(lows)
    if hi - lo >= 1:
        return [(0.0, 1.0)]
    if floor(lo) == floor(hi):
        return [(float(lo % 1), float(hi % 1))]
    return [(0.0, float(hi % 1)), (float(lo % 1), 1.0)]


def project_visits(rows, horizontal):
    rates = rate_bounds(rows, horizontal)
    holdouts = Counter()
    for row in rows:
        training = row["markers"][:-1]
        held = row["markers"][-1]
        projected = project(training, rates, held["line"])
        lo, hi = held["interval"]
        if hi < projected[0] or lo > projected[1]:
            state = "disjoint"
        elif lo <= projected[0] <= projected[1] <= hi:
            state = "contained"
        else:
            state = "compatible"
        holdouts[state] += 1
        row["held_marker"] = state
        edge = project(training, rates, 56)
        row["counterfactual_compare_56"] = list(map(str, edge))
        row["pre_stop_divider_phase"] = divider_projection(row["write_issue_cpu"], edge, rates, horizontal)
    return dict(period_cpu=list(map(float, rates)), holdouts=dict(holdouts),
                phase_narrow=sum(row["pre_stop_divider_phase"] != [(0.0, 1.0)] for row in rows))


def observe_bank(row, origin):
    pre = bool(row["bank_before"][1] & BANK)
    shot = bool(row["current"]["value"] & BANK)
    after = bool(row["bank_after"][1] & BANK)
    # The early and late snapshots may surround refresh or a reset of
    # the RI schedule. Only the sampled bit and the apertures are known.
    first = None
    if pre != after:
        first = [relative(row["bank_before"][0], 0, origin), row["read_close_cpu"]] if pre != shot else [
            row["read_issue_cpu"], relative(row["bank_after"][2], 1, origin)]
    return dict(early=int(pre), sampled=int(shot), late=int(after),
                changed_at_read=pre != shot, changed_by_late=pre != after,
                single_transition_bracket_cpu=first)


def summarize(packet):
    rows = [r for r in packet["rows"] if not r["flags"] and "read_issue_cpu" in r]
    if not rows:
        return {}
    groups = defaultdict(list)
    matches = defaultdict(dict)
    ordered = defaultdict(list)
    latency = []
    for row in rows:
        phase, age = row["offer"]["phase"], row["read_age_cpu"]
        key = row["stop_age"], row["target_shift_count"], phase, age
        matches[key][row["arm"]] = row
        if row["arm"] == "bank":
            row["bank"] = observe_bank(row, packet["origin"])
        if row["arm"] != "neutral":
            continue
        groups[age, phase % 3].append(row)
        ordered[row["stop_age"], row["target_shift_count"], phase].append(row)
        baseline = 25 + (row["current"]["phase"] % 3 == 1)
        if row["current"]["clocks"] != baseline:
            latency.append(dict(index=row["index"], age=age, phase=phase,
                                value=row["current"]["value"], clocks=row["current"]["clocks"],
                                baseline=baseline))
    paired = []
    for key, pair in sorted(matches.items()):
        if not {"neutral", "bank"} <= pair.keys():
            continue
        neutral, bank = pair["neutral"], pair["bank"]
        apertures = neutral["write_age_cpu"], bank["write_age_cpu"]
        overlap = max(apertures[0][0], apertures[1][0]) <= min(apertures[0][1], apertures[1][1])
        paired.append(dict(neutral=neutral["index"], bank=bank["index"], ages=key,
                           beam_apertures_intersect=overlap, value=neutral["current"]["value"],
                           current_clocks=neutral["current"]["clocks"], bank_observation=bank["bank"]))
    cohorts = [
        dict(age=age, residue=phase, values=sorted({r["current"]["value"] & LINE_MASK for r in group}),
             clocks=sorted({r["current"]["clocks"] for r in group}),
             shifts=sorted({r["target_shift_count"] for r in group}))
        for (age, phase), group in sorted(groups.items())
    ]
    inversions = [
        dict(first_zero=a["index"], later_old=b["index"], issue_ages=[a["read_age_cpu"], b["read_age_cpu"]],
             return_ages=[a["return_age_cpu"], b["return_age_cpu"]])
        for group in ordered.values() for a, b in combinations(sorted(group, key=lambda r: r["read_age_cpu"]), 2)
        if a["read_age_cpu"] < b["read_age_cpu"] and not a["current"]["value"] & LINE_MASK
        and b["current"]["value"] & LINE_MASK
    ]
    try:
        epoch = project_visits(rows, packet["horizontal"])
    except ValueError as error:
        epoch = dict(error=str(error))
    slot_counts = Counter(tuple(r.get("compatible_strobes", [])) for r in packet["rows"] if r["arm"] in TIMED_PORTS)
    slots = dict(incompatible=slot_counts[()], only_22=slot_counts[(22,)], only_23=slot_counts[(23,)],
                 both=slot_counts[(22, 23)])
    return dict(epoch=epoch, phase_and_age=cohorts, issue_inversions=inversions,
                latency_excursions=latency, bank_siblings=paired, register_slots=slots)


def complete_row(row):
    if row["flags"]:
        return False
    if row["arm"] in ("stopped", "running"):
        return True
    return ("read_issue_cpu" in row and row["read_age_cpu"] == row["nominal_age"] and
            row["offer"]["phase"] == (row["requested_phase"] + 9) % 6 and
            (row["arm"] not in TIMED_PORTS or bool(row["compatible_strobes"])) and
            all(r["halves"] < 4 and r["interval"][0] <= r["interval"][1] for r in row["markers"]))


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
        packet["summary"] = summarize(packet)
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        print(f'VRS1 /{packet["profile"]} {packet["count"]}/{packet["expected"]} flags={packet["flags"]:#x}')
        summary = packet["summary"]
        if summary:
            print("Video compare epoch", summary["epoch"])
            print("Register slot law", summary["register_slots"])
            print("Neutral age/residue outcomes", [s for s in summary["phase_and_age"] if 22 <= s["age"] <= 33])
            print("BANK siblings", len(summary["bank_siblings"]), "latency excursions", len(summary["latency_excursions"]))
        if args.check and (packet["flags"] or packet["count"] != packet["expected"] or
                           any(not complete_row(r) for r in packet["rows"]) or
                           packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
            raise ValueError("VRS1 scoped verdict failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
