#!/usr/bin/env python3
"""Decode PDF1 and compare its posted-store and dirty-refill timing."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

ID = 2519
HEADER = Struct(">29I")
ROW = Struct(">37I")
GAP_PCS = Struct(">2I")
GAP_ROW = Struct(">38I")
TURN_PCS = Struct(">5I")
ENTRY = Struct(">I")
PAIR = ("warm", "cold", "warm_follower")
STATES = ("hit", "dirty", "clean")
GAPS = (0, 4, 8, 12, 16, 24, 32)
DISTANCES = (2, 3, 5, 9, 13, 17, 21, 25, 33, 66)
DIRTY_DISTANCES = (2, 5, 66)
U32 = 0xffffffff


def elapsed(start, end):
    return (end - start) & U32


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PDF1 header")
    (magic, version, argument, count, expected, stride, flags, runner, slots, first, follower,
     destination, stamp, demand, victim, sink, prime_post, prime_first, prime_final, initial_ri,
     final_ri, control, hstart, vstart, hsync, vsync, leap, origin, ticks) = HEADER.unpack_from(raw)
    if magic != 0x50444631 or version not in (1, 2, 3, 4, 5, 6) or stride != (GAP_ROW if version >= 3 else ROW).size:
        raise ValueError("Invalid PDF1 header")
    distance = version == 5
    legacy_entry = version == 6 and argument in (0, 1, 2)
    device = version == 6 and argument == 10
    if version == 6 and not (legacy_entry or device):
        raise ValueError("Invalid PDF1 version-6 selection")
    phases = range(6) if argument and version >= 2 else (0, 3)
    leads = (384, 1024) if argument not in (0, 7, 10) else (384,)
    legacy_phases = range(3) if legacy_entry and argument == 0 else phases
    expected_legacy = 2 * len(leads) * len(legacy_phases) * 24 if argument in (0, 1, 2) else 0
    offset = HEADER.size
    pcs = dict(runner=runner, slots=slots, first=first, follower=follower, destination=destination, stamp=stamp)
    expected_gap = 0
    expected_turn = 0
    if version >= 3:
        if len(raw) < offset + GAP_PCS.size:
            raise ValueError("Truncated PDF1 gap PCs")
        gap_open, gap_slots = GAP_PCS.unpack_from(raw, offset)
        pcs.update(demand_sw=first + 4, redirect_count=follower + 4)
        if distance:
            pcs.update(distance_open=gap_open, distance_slots=gap_slots, distance_jump=slots + 8)
        else:
            pcs.update(gap_open=gap_open, gap_slots=gap_slots, gap_jump=gap_slots + 20)
        offset += GAP_PCS.size
        if argument in (0, 3, 4):
            expected_gap = 2 * len(leads) * 6 * len(STATES) * (1 + 2 * len(GAPS))
    if version >= 4:
        if len(raw) < offset + TURN_PCS.size:
            raise ValueError("Truncated PDF1 turn PCs")
        turn_open, turn_slots, far, far_prime, row_prime = TURN_PCS.unpack_from(raw, offset)
        offset += TURN_PCS.size
        if device:
            pcs.update(device_open=turn_open, device_jump=turn_slots + 20,
                       separate_destination=far, separate_stamp=far + stamp - destination)
        elif not distance:
            pcs.update(turn_open=turn_open, turn_slots=turn_slots, turn_jump=turn_slots + 20,
                       turn_far=far, turn_far_stamp=far + 4)
        if argument in (0, 5, 6, 7):
            expected_turn = 2 * len(leads) * len(phases) * 2 * 3 * 2 * len(STATES) * (2 if argument == 7 else 1)
    if device:
        forward = [(384, phase, 1, cold, state, posted, placement)
                   for phase in phases for placement in (0, 1) for posted in (0, 1)
                   for cold in (0, 1) for state in range(len(STATES))]
        schedule = ([(0, *cell) for cell in forward] +
                    [(1, *cell) for cell in reversed(forward)])
        valid = argument == 10 and expected == len(schedule)
    elif distance:
        plans = ([(lead, gap, 0) for lead in leads for gap in DISTANCES] +
                 [(leads[0], gap, 1) for gap in DIRTY_DISTANCES])
        forward = [(lead, phase, pair, dirty, dirty, posted, gap)
                   for lead, gap, dirty in plans for phase in phases
                   for posted in (0, 1) for pair in range(len(PAIR))]
        order = (1, 0) if argument == 9 else (0, 1)
        schedule = [(visit, *cell) for visit in order for cell in (forward[::-1] if visit else forward)]
        valid = argument in (8, 9) and expected == len(schedule)
    else:
        valid = (argument in range(3 if version < 3 else 5 if version == 3 else 8)
                 and expected == expected_legacy + expected_gap + expected_turn)
    if not valid:
        raise ValueError("Invalid PDF1 selection")
    rows_end = offset + count * stride
    entries = count if distance else min(count, expected_legacy) if legacy_entry else 0
    if count > expected or len(raw) != rows_end + entries * ENTRY.size:
        raise ValueError("Invalid PDF1 packet size")
    rows = []
    keys = set()
    row_format = GAP_ROW if version >= 3 else ROW
    for index, words in enumerate(row_format.iter_unpack(raw[offset:rows_end])):
        (visit, lead, phase, pair, cold, state, posted, failed, cycles, ri_before, start,
         *fields) = words[:37]
        sweep = expected_legacy <= index < expected_legacy + expected_gap
        turn = not distance and not device and index >= expected_legacy + expected_gap
        detail = words[37] if version >= 3 else 0
        if visit > 1 or lead not in leads:
            raise ValueError("Invalid PDF1 visit metadata")
        if distance or device:
            if (visit, lead, phase, pair, cold, state, posted, detail) != schedule[index]:
                raise ValueError("Invalid PDF1 device arm" if device else "Invalid PDF1 first-fetch distance arm")
            posts = 2 * posted
            kind = PAIR[pair]
        elif sweep:
            if (phase >= 6 or pair != len(PAIR) or cold or state >= len(STATES) or posted > 2
                    or detail not in GAPS or (not posted and detail)):
                raise ValueError("Invalid PDF1 gap arm")
            posts = posted
            kind = "hot_gap"
        elif turn:
            if (phase not in phases or pair != len(PAIR) + 1 or cold > 1 or state >= len(STATES)
                    or posted or detail >= (12 if argument == 7 else 6)):
                raise ValueError("Invalid PDF1 victim turn arm")
            posts = 0
            kind = "victim_turn"
        else:
            opening = phase - visit * 3 if legacy_entry and argument == 0 else phase
            if opening not in legacy_phases or pair >= len(PAIR) or max(cold, state, posted) > 1 or detail:
                raise ValueError("Invalid PDF1 original arm")
            posts = 2 * posted
            kind = PAIR[pair]
        key = visit, lead, phase, pair, cold, state, posted, detail
        if key in keys:
            raise ValueError("Duplicate PDF1 visit")
        keys.add(key)
        counts = fields[:6]
        slot, edge_lo, edge_hi, gate, ri_close = fields[6:11]
        pre, post, primers = fields[11:15], fields[15:19], fields[19:22]
        marker, old_demand, old_victim, done = fields[22:]
        half = elapsed(*counts[:2]) - 1
        slot_count = elapsed(counts[2], slot)
        row = dict(visit=visit, lead=lead, phase=phase, pair=kind, final_cold=bool(cold),
                         dirty=state == 1, cache_state=STATES[state], posted=posts, flags=failed, cycles=cycles,
                         origin=start, counts=counts, slot=slot, slot_count=slot_count,
                         slot_cpu=[2 * slot_count - half, 2 * slot_count + 1 - half],
                         destination_after_slot=elapsed(slot, counts[3]),
                         half=half, raw_phase=(2 * (counts[2] % 3) + half) % 6,
                         edge=[edge_lo, edge_hi], gate=gate,
                         opening=[elapsed(edge_hi, counts[2]), elapsed(edge_lo, counts[2])],
                         ri=[ri_before, ri_close], tags=[pre, post], primes=primers,
                         marker=marker, backing=[old_demand, old_victim], done=done)
        if sweep:
            last = gap_slots + 4 - 4 * detail
            row.update(gap=detail, store_pcs=list(range(last - 4 * (posts - 1), last + 1, 4)) if posts else [])
        if legacy_entry and index < expected_legacy:
            entry, = ENTRY.unpack_from(raw, rows_end + index * ENTRY.size)
            lower = 2 * elapsed(counts[2], entry) - half
            row.update(entry_count=entry, entry_cpu=[lower, lower + 1] if done else None)
        if distance:
            entry, = ENTRY.unpack_from(raw, rows_end + index * ENTRY.size)
            entry_cpu = 2 * elapsed(counts[2], entry) - half if done else None
            last = slots + 4 - 4 * (detail - 2)
            row.update(distance=detail, entry_count=entry,
                       entry_cpu=[entry_cpu, entry_cpu + 1] if done else None,
                       store_pcs=[last - 4, last] if posts else [])
        if device:
            displacement = far - destination if detail else 0
            row.update(device="separate" if detail else "sibling", final_pc=destination + displacement,
                       victim=victim + displacement, victim_prime_addr=prime_final + displacement,
                       opening_phase=(2 * elapsed(start, counts[2]) + half) % 6 if done else None)
        if turn:
            delayed, placement = divmod(detail, 6)
            remote, prime = divmod(placement, 3)
            alu = 6 * delayed
            row.update(victim_prime=("victim_read", "other_read", "other_write")[prime],
                       follower_alu=alu, follower_count_pc=follower + 4 * (1 + alu),
                       victim_prime_addr=row_prime if prime == 0 else prime_final,
                       final_region="separate" if remote else "victim",
                       final_pc=far if remote else destination, far_prime_addr=far_prime)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), version=version, argument=argument, complete=count, expected=expected,
                flags=flags, origin=origin, ticks=ticks, ri=[initial_ri, final_ri],
                pcs=pcs,
                data=dict(demand=demand, victim=victim, sink=sink, primes=[prime_post, prime_first, prime_final]),
                vi=dict(control=control, hstart=hstart, vstart=vstart, hsync=hsync, vsync=vsync, leap=leap),
                rows=rows)


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(r["flags"] for r in report["rows"])):
        raise ValueError("Incomplete or failing PDF1 visits")


def compare(kind, stratum, rows):
    low = max(r["opening"][0] for r in rows)
    high = min(r["opening"][1] for r in rows)
    result = dict(kind=kind, stratum=stratum, opening=[low, high] if low <= high else None,
                  rows=[[r["pair"], r["final_cold"], r["dirty"], r["posted"]] for r in rows])
    for field in ("cycles", "slot_count", "destination_after_slot"):
        values = [r[field] for r in rows]
        a, b = values[:2]
        result[field] = dict(absolute=values, first=b - a)
        if len(values) == 4:
            c, d = values[2:]
            result[field].update(second=d - c, interaction=d - c - (b - a))
    return result


def contrasts(report):
    if report["version"] >= 5:
        return
    cohorts = {}
    for r in report["rows"]:
        if r["flags"] or r["pair"] not in PAIR:
            continue
        cohort = cohorts.setdefault((r["visit"], r["lead"], r["phase"]), {})
        cohort[r["pair"], r["final_cold"], r["dirty"], r["posted"]] = r
    for (visit, lead, phase), cohort in sorted(cohorts.items()):
        if len(cohort) != 24:
            continue
        base = dict(visit=visit, lead=lead, phase=phase)
        for cold in (False, True):
            for dirty in (False, True):
                for pair in ("cold", "warm_follower"):
                    keys = [("warm", cold, dirty, 0), ("warm", cold, dirty, 2),
                            (pair, cold, dirty, 0), (pair, cold, dirty, 2)]
                    yield compare("posted_first_pair", dict(base, pair=pair, final_cold=cold, dirty=dirty),
                                  [cohort[k] for k in keys])
                for posted in (0, 2):
                    keys = [("warm_follower", cold, dirty, posted), ("cold", cold, dirty, posted)]
                    yield compare("sequential_follower", dict(base, final_cold=cold, dirty=dirty, posted=posted),
                                  [cohort[k] for k in keys])
        for pair in PAIR:
            for posted in (0, 2):
                keys = [(pair, False, False, posted), (pair, False, True, posted),
                        (pair, True, False, posted), (pair, True, True, posted)]
                yield compare("dirty_destination", dict(base, pair=pair, posted=posted), [cohort[k] for k in keys])


def gap_contrasts(report):
    cohorts = {}
    for r in report["rows"]:
        if not r["flags"] and r["pair"] == "hot_gap":
            cohort = cohorts.setdefault((r["visit"], r["lead"], r["phase"]), {})
            cohort[r["posted"], r["gap"], r["cache_state"]] = r
    for (visit, lead, phase), cohort in sorted(cohorts.items()):
        for posts, gap in sorted({(posts, gap) for posts, gap, _ in cohort if posts}):
            for control, target in (("hit", "clean"), ("hit", "dirty"), ("clean", "dirty")):
                keys = [(0, 0, control), (posts, gap, control), (0, 0, target), (posts, gap, target)]
                if all(k in cohort for k in keys):
                    rows = [cohort[k] for k in keys]
                    item = compare("posted_gap", dict(visit=visit, lead=lead, phase=phase, posts=posts,
                                                     gap=gap, control=control, target=target), rows)
                    item["store_pcs"] = rows[-1]["store_pcs"]
                    yield item


def turn_contrasts(report):
    cohorts = {}
    for r in report["rows"]:
        if not r["flags"] and r["pair"] == "victim_turn":
            key = r["visit"], r["lead"], r["phase"], r["victim_prime"], r["final_region"], r["follower_alu"]
            cohorts.setdefault(key, {})[r["cache_state"], r["final_cold"]] = r
    for (visit, lead, phase, prime, region, alu), cohort in sorted(cohorts.items()):
        for control, target in (("hit", "clean"), ("clean", "dirty")):
            keys = [(control, False), (control, True), (target, False), (target, True)]
            if all(k in cohort for k in keys):
                rows = [cohort[k] for k in keys]
                item = compare("victim_turn", dict(visit=visit, lead=lead, phase=phase, prime=prime,
                                                   region=region, alu=alu, control=control, target=target), rows)
                for field in ("cycles", "slot_count", "destination_after_slot"):
                    a, b, c, d = item[field]["absolute"]
                    item[field].update(hot_target_minus_control=c - a, cold_target_minus_control=d - b)
                yield item



def distance_contrasts(report):
    cohorts = {}
    for row in report["rows"]:
        if "distance" not in row or row["flags"]:
            continue
        key = row["visit"], row["lead"], row["phase"], row["distance"], row["dirty"]
        cohorts.setdefault(key, {})[row["pair"], row["posted"]] = row
    for (visit, lead, phase, distance, dirty), cohort in sorted(cohorts.items()):
        for pair in ("cold", "warm_follower"):
            keys = [("warm", 0), ("warm", 2), (pair, 0), (pair, 2)]
            if any(key not in cohort for key in keys):
                continue
            arms = [cohort[key] for key in keys]
            strata = dict(visit=visit, lead=lead, phase=phase, distance=distance, dirty=dirty, pair=pair)
            item = compare("posted_fetch_distance", strata, arms)
            checkpoints = [row["entry_cpu"] for row in arms]
            if all(window is not None for window in checkpoints):
                def difference(a, b):
                    return [b[0] - a[1], b[1] - a[0]]

                warm = difference(*checkpoints[:2])
                cold = difference(*checkpoints[2:])
                item["entry_cpu"] = dict(absolute=checkpoints, first=warm, second=cold,
                                         interaction=difference(warm, cold))
            yield item


def device_contrasts(report):
    cohorts = {}
    for row in report["rows"]:
        if "device" not in row or row["flags"]:
            continue
        key = row["visit"], row["lead"], row["phase"], row["posted"], row["final_cold"]
        cohorts.setdefault(key, {})[row["device"], row["cache_state"]] = row
    for (visit, lead, phase, posted, cold), cohort in sorted(cohorts.items()):
        base = dict(visit=visit, lead=lead, phase=phase, posted=posted, final_cold=cold)
        for state in STATES:
            keys = [("separate", state), ("sibling", state)]
            if all(key in cohort for key in keys):
                yield compare("sibling_minus_separate", dict(base, state=state), [cohort[key] for key in keys])
        for device in ("sibling", "separate"):
            keys = [(device, "clean"), (device, "dirty")]
            if all(key in cohort for key in keys):
                yield compare("dirty_minus_clean", dict(base, device=device), [cohort[key] for key in keys])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = (list(contrasts(report)) + list(gap_contrasts(report)) +
                               list(turn_contrasts(report)) + list(distance_contrasts(report)) +
                               list(device_contrasts(report)))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
