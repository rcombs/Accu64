#!/usr/bin/env python3
"""Check CWH1 and locate each cartridge-copy visit on its independent BANK edge."""

import argparse
from fractions import Fraction
import json
from math import ceil
from pathlib import Path
from struct import Struct

from check_ifetch_sp_pause_aperture import (
    BAD_APERTURE, GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT, decode_row,
    delta, markers, train, triplets, witness_interval,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

QUIET, ACTIVE, SWEEP_LAST = 0xD4, 0xD6, 0xE1
HANDOFF, GAP, GAP_LAST = 0xE2, 0xE6, 0xE9
DENSE, TWO_GAPS, LAST = 0xEA, 0xEC, 0xED
AGES, STEP, FIRST_AGE, QUIET_AGE = 59, 84, 720, 3680
ARMS = ("alu", "cart-lw", "dmem-sw", "copy")
CELL = 2 * len(ARMS)
PI = Struct(">21I")
DOM1 = (0x40, 0x12, 7, 3)
CART_FIRST, CART_STEP, LIMIT = 0x39A25504, 0x26F, 6
TRIP_CLOCKS = (180, 393, 183, 399)
GAP_CLOCKS = (210, 423, 213, 426)
GAP_TWO_CLOCKS = (240, 453, 243, 456)
CLOCKS_BY_GAP = (TRIP_CLOCKS, GAP_CLOCKS, GAP_TWO_CLOCKS)
RETURN_AGES = 44


def case(profile, index, cart, page):
    sweep = profile >= ACTIVE
    rows = CELL * (AGES + 2 * PHASES if sweep else 5 * PHASES)
    reverse = bool((profile - QUIET) & 1)
    walk = rows - 1 - index if reverse else index
    slot, arm = divmod(walk // 2, len(ARMS))
    panel = (profile - ACTIVE) // 2
    crossing = sweep and slot < AGES
    quiet = 0 if crossing else slot - (AGES if sweep else 0)
    geometry = quiet // PHASES
    trips = LIMIT if crossing else (2 + 4 * geometry if sweep else 2 + 2 * min(geometry, 2))
    source = cart + (page - (44 if geometry == 3 else 12) if geometry >= 3 else 0)
    phase = (slot + panel if crossing else quiet) % PHASES
    gap = int(profile >= GAP) + int(profile >= TWO_GAPS)
    window = -1 if profile >= SWEEP_LAST - 1 else panel
    age = QUIET_AGE
    if crossing and profile >= DENSE:
        launch = slot >= RETURN_AGES
        trip = CLOCKS_BY_GAP[gap][arm] * 2 // 3
        target = 180 + trip + (15 if launch else 147) + 20 * (gap - 1)
        age = 3 * target // 2 + (slot - RETURN_AGES if launch else slot) + LAUNCH_BIAS[phase % 3]
    elif crossing and profile >= HANDOFF:
        clock = CLOCKS_BY_GAP[gap]
        if panel & 1:
            trip = clock[arm if arm & 1 else 1] * 2 // 3
            target = 180 + trip + 116 + 20 * gap
            offset = slot
        else:
            target = 180 + 4 * clock[arm] // 3 - (27 if slot < 28 else 8)
            offset = slot if slot < 28 else slot - 28
        age = (3 * target + 1) // 2 + offset + LAUNCH_BIAS[phase % 3]
    elif crossing:
        age = FIRST_AGE + window * STEP + (3 * slot + 1) // 2
    return dict(planned_slot=slot, automatic_expected=1 - walk % 2, arm=arm, treatment=ARMS[arm],
                source_expected=source, trips_expected=trips, crossing=crossing,
                phase_expected=phase, requested_edge_age=age, gap=gap, dense=profile >= DENSE)


def decode(data):
    mailbox = None
    if data[:4] != b"CWH1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    last = LAST if version >= 8 else GAP_LAST if version >= 5 else SWEEP_LAST
    if (magic, groups) != (0x43574831, 1) or version not in range(1, 10) or not QUIET <= profile <= last:
        raise ValueError("Invalid CWH1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and CWH1 selector disagree")
    cart, first, page, pi_set, *pi = PI.unpack_from(data, HEADER.size)
    offset = HEADER.size + PI.size
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, offset)
    start = offset + GROUP.size
    end = start + MARKERS * MARK.size
    expected_rows = CELL * (AGES + 2 * PHASES if profile >= ACTIVE else 5 * PHASES)
    if trained > MARKERS or count > expected_rows or len(data) != end + count * STRIDE:
        raise ValueError("Invalid CWH1 packet dimensions")
    rows = []
    for i in range(count):
        offset = end + i * STRIDE
        start_witness = offset + VISIT.size + WORDS.size
        witnesses = [witness(data, start_witness + j * WITNESS.size, i * 4 + j) for j in range(4)]
        row = decode_row(data, offset, i, witnesses)
        row["loaded_last"] = row.pop("warm")
        row["source_after"] = row.pop("requested_count")
        source, trips, first_store, last_store = WORDS.unpack_from(data, offset + VISIT.size)
        rows.append(dict(row, **case(profile, i, cart, page), trips=trips,
                         source=source, first_store=first_store, last_store=last_store))
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    return dict(profile=profile, version=version, flags=flags, elapsed=elapsed, saved=saved,
                group=group, mailbox=mailbox,
                expected_rows=expected_rows, cart=cart, first=first, page=page, pi_set=pi_set,
                pi_saved=pi[:4], pi_live=pi[4:8], pi_restored=pi[8:12], cart_identity=pi[12:])


def seed(index):
    return ~(0x5F217F64 ^ ((index + 1) * 0x183D)) & 0xFFFFFFFF


def timing_matches(row, extra):
    arm, trips = row["arm"], row["trips"]
    start = 89 + LAUNCH_BIAS[row["phase"] % 3] + row["half"]
    gap = row.get("gap", False)
    clock = CLOCKS_BY_GAP[gap]
    loop = trips * clock[arm] + extra - (3 if arm == 3 and not gap else 0)
    offsets = (0, 180, 210 + loop + bool(arm & 2), 330 + loop, 510 + loop, 513 + loop)
    stamps = (row["entry"], *row["interior"], row["terminal"], row["drain"], row["closing"][0])
    return (row["clocks"] == 602 + LAUNCH_BIAS[row["phase"] % 3] + loop and
            all(delta(stamp, row["opening"][2]) == (start + offset) // 2
                for stamp, offset in zip(stamps, offsets, strict=True)))


def pi_cost(turn, arm, gap):
    turn -= 20 * (gap - 1)
    one_gap_copy = gap == 1 and arm == 3
    if 18 <= turn <= (23 if gap == 1 else 21):
        if one_gap_copy and turn == 21:
            return 6
        return 3 if turn in (19, 20) else 0
    if not 148 <= turn <= 175:
        return None
    if one_gap_copy:
        if turn == 164:
            return 6
        if turn in (152, 171):
            return 3
    return 3 if turn in (151, 162, 163, 170) else 0


def predicted_costs(row, edge, version):
    arm = row["arm"]
    bias = LAUNCH_BIAS[row["phase"] % 3]
    lo, hi = (ceil((Fraction(t) - 2 * bias) / 3) for t in edge)
    if row.get("gap"):
        if version < 6:
            return (lo, hi), []
        trip = CLOCKS_BY_GAP[row["gap"]][arm] * 2 // 3
        turns = {(k - 180) % trip for k in range(lo, hi + 1)}
        if arm == 0:
            return (lo, hi), sorted({3 if k % 20 in (0, 1, 8) else 0 for k in turns})
        costs = {k % trip: 6 if k in (-2, 2) else 3 for k in (-4, -3, -2, -1, 0, 1, 2, 8, 9)} if arm & 2 else {}
        if version >= 9 and row.get("dense") and arm & 1:
            costs.update((k, cost) for k in turns if (cost := pi_cost(k, arm, row["gap"])) is not None)
        return (lo, hi), sorted({costs[k] for k in turns}) if turns <= costs.keys() else []
    trip = 2 * TRIP_CLOCKS[arm] // 3
    fetches = [0] + [(142 if arm & 1 else 0) + 20 * i for i in range(1, 6)]
    exposed = {start + phase for start in fetches for phase in (0, 1, 8)}
    if arm & 1:
        exposed.add(150)
        if version in (2, 3):
            exposed.update((142, 143))
    turns = {(k - 180) % trip for k in range(lo, hi + 1)}
    if version >= 5:
        if arm & 1:
            # Only the specifically tested slot groups extend the
            # established cartridge successor-fetch score.
            first_quiet = 12 if arm & 2 else 1
            supported = ({0, *range(1, first_quiet + 1), *range(120, 132), *range(138, 242),
                          242, 243, 250, *range(261, trip)} | ({260} if arm == 1 else set()))
            exposed.difference_update((1, 8))
            exposed.update({0, 131, 142, 143, *range(261, trip)})
            exposed.intersection_update(supported)
        elif arm == 2:
            supported = {*range(20, 100), 0, 1, 2, 8, 9, 118, 119, 120, 121}
            exposed.update({0, 1, 2, 8, 9, 118, 119, 120, 121})
        else:
            supported = set(range(trip))
        costs = {turn: (6 if arm == 2 and turn in (2, 120) else 3 if turn in exposed else 0)
                 for turn in turns}
        if turns <= supported:
            return (lo, hi), sorted(set(costs.values()))
        return (lo, hi), []
    if version >= 3 and arm:
        first = 148 if version >= 4 and arm & 1 else 20
        last = 242 if arm & 1 else 100
        if min(turns) < first or max(turns) >= last:
            return (lo, hi), []
    return (lo, hi), sorted({3 if turn in exposed else 0 for turn in turns})


def verify_row(row, packet, training, allowed_flags):
    group = packet["group"]
    index, arm, trips = row["index"], row["arm"], row["trips_expected"]
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (row["planned_slot"], row["automatic_expected"], row["phase_expected"],
                half, clocks, 2 if row["crossing"] else 1)
            or not row["complete"] or row["flags"] & ~allowed_flags or phase != row["phase"]
            or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed setup, timing or the declared opening")
    verify_pause(row, group)

    if packet["version"] >= 7:
        lo, hi = row["plan"]
        edge = (4 * row["line"] * group["period"] + lo + (hi - lo + 2) // 2) // 2
        age = edge - 2 * delta(row["target"], group["base"]) - half
        if age - row["requested_edge_age"] not in (0, 1):
            raise ValueError(f"Visit {index} changed the declared edge age by more than one CPU clock")
        row["scheduled_edge_age"] = age

    source = row["source_expected"]
    first = packet["first"] + (source - packet["cart"]) // 4
    data = [CART_FIRST + (first + j) * CART_STEP if arm & 1 else STORE_VALUE for j in (0, trips - 1)]
    stores = data if arm & 2 else [seed(0), seed(trips - 1)]
    if ((row["source"], row["trips"], row["source_after"], row["loaded_last"],
         row["prime"], row["tag"], row["vi"], row["first_store"], row["last_store"])
            != (source, trips, source + 4 * trips, data[-1], STORE_VALUE, 0x54BC, 0, *stores)):
        raise ValueError(f"Visit {index} disagrees with the source, result or store witnesses")

    period_half = 4 * group["period"] + sum(training.rates) / 2
    projected, residuals = witness_interval(group, row, period_half, training.rates)
    opening = row["opening"][2]
    origin = 4 * (delta(opening, group["base"]) - row["line"] * group["period"]) + 2 * half
    lo, hi = (op(g, p - origin) for op, g, p in zip((max, min), row["guest_edge"], projected, strict=True))
    if lo > hi:
        raise ValueError(f"Visit {index} disagrees with the independent BANK projection")
    row["edge_half_cpu_clocks"] = [str(lo), str(hi)]
    row["witness_residual_bounds"] = residuals
    row["closing_half"] = close_half
    taps = (row["entry"], *row["interior"], row["terminal"], row["drain"])
    row["tap_brackets_cpu_clocks"] = [
        [2 * delta(tap, opening) - half, 2 * delta(tap, opening) - half + 1] for tap in taps]
    if (not row["crossing"] and (not row["gap"] or packet["version"] >= 6)
            and (packet["qualified_cart"] or not arm & 1)
            and not timing_matches(row, 0)):
        raise ValueError(f"Visit {index} has unqualified quiet timing")


def analyze(packet, allow_model_mismatch=False):
    group = packet["group"]
    allowed_flags = BAD_APERTURE if packet["version"] >= 2 and allow_model_mismatch else 0
    if (packet["flags"] != group["flags"] or packet["flags"] & ~allowed_flags
            or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or not packet["pi_set"] or packet["page"] != 512 or packet["cart"] % packet["page"]
            or tuple(packet["pi_live"]) != DOM1 or packet["pi_saved"] != packet["pi_restored"]
            or len(group["rows"]) != packet["expected_rows"] or len(group["training"]) != MARKERS
            or packet["mailbox"] and passing_result(packet["mailbox"]) != (packet["flags"] == 0)):
        raise ValueError(f"CWH1 incomplete or failed ({packet['flags']:#x})")
    signature, _, _, version, revision = packet["cart_identity"]
    packet["qualified_cart"] = (signature, version, revision) == (0x53437632, 0x00020014, 2)
    training = train(group)
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    quiet = {}
    for row in group["rows"]:
        verify_row(row, packet, training, allowed_flags)
        if not row["crossing"]:
            key = row["arm"], row["phase"], row["automatic"], row["source"], row["trips"]
            quiet[key] = row
    packet["quiet_slopes"] = []
    for key, long in quiet.items():
        if long["source"] != packet["cart"] or long["trips"] == 2:
            continue
        short = quiet[(*key[:-1], 2)]
        step = long["trips"] - short["trips"]
        packet["quiet_slopes"].append(dict(arm=long["treatment"], phase=long["phase"],
                                          automatic=long["automatic"], trips=long["trips"],
                                          cpu_clocks_per_trip=str(Fraction(long["clocks"] - short["clocks"], step))))
    for row in group["rows"]:
        if row["crossing"]:
            control = quiet[row["arm"], row["phase"], row["automatic"], row["source"], row["trips"]]
            row["quiet_index"] = control["index"]
            row["excess_clocks"] = row["clocks"] - control["clocks"]
            row["signed_tap_count"] = [delta(tap, row["opening"][2]) - delta(sham, control["opening"][2])
                                      for tap, sham in zip((row["entry"], *row["interior"], row["terminal"], row["drain"]),
                                                           (control["entry"], *control["interior"], control["terminal"], control["drain"]),
                                                           strict=True)]
            version = packet["version"]
            row["guest_slots"], row["guest_costs"] = predicted_costs(row, row["guest_edge"], version)
            row["fitted_slots"], row["fitted_costs"] = predicted_costs(row, row["edge_half_cpu_clocks"], version)
            row["taps_match_observed_cost"] = timing_matches(row, row["excess_clocks"])
            row["model_excludes"] = bool(row["fitted_costs"]) and not any(
                timing_matches(row, extra) for extra in row["fitted_costs"])
            if packet["version"] >= 2 and (packet["qualified_cart"] or not row["arm"] & 1):
                rejected = bool(row["guest_costs"]) and not any(timing_matches(row, extra) for extra in row["guest_costs"])
                if rejected != bool(row["flags"] & BAD_APERTURE):
                    raise ValueError(f"Visit {row['index']} has an inconsistent aperture verdict")
    if bool(group["flags"] & BAD_APERTURE) != any(row["flags"] & BAD_APERTURE for row in group["rows"]):
        raise ValueError("CWH1 waveform flags disagree with its visits")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="check guards, timings and the independent BANK fit")
    parser.add_argument("--allow-model-mismatch", action="store_true", help="decode a provisional aperture failure")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                analyze(packet, args.allow_model_mismatch)
            packets.append(dict(packet, path=str(path)))
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
