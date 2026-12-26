#!/usr/bin/env python3
"""Decode the PPH1 precursor, posted stores and cold redirect packet."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

ID = 2530
COMPANION = 2543
FIRST_FETCH = 2852
HEADER = Struct(">34I")
EXTENSION = Struct(">2I")
ROWS = {1: Struct(">45I"), 2: Struct(">46I"), 3: Struct(">49I")}
MASK = (1 << 32) - 1
SPACINGS = (0, 3, 6, 9, 12, 18, 128)
LEGACY_DEFAULT = 2 * 6 * 16
SPACING_AT_ONE_AGE = 2 * len(SPACINGS) * 6 * 2 * 3
SUCCESSORS = ("original", "cold", "resident", "admission", "first-cold", "first-resident", "residual-cold")
PRECURSORS = (0, 12, 128)
POST_GAPS = (0, 4, 8, 16, 32)
DEFAULT_GAPS = (0, 8, 32)
SUCCESSOR_CELLS = 6 * 4
FIRST_CONDITIONS = ((0, 0), (0, 1), (0, 2), (12, 0), (12, 1), (128, 0), (128, 1))
FIRST_VISIT = len(FIRST_CONDITIONS) * 2 * SUCCESSOR_CELLS
RESIDUAL_STORES = (0, 1, 3)
RESIDUAL_CELLS = len(RESIDUAL_STORES) * SUCCESSOR_CELLS
RESIDUAL_DWELLS = {0: (0, 12), 2: (0, 1, 2, 3, 6, 8), 3: (10, 12, 14, 16, 24)}


def residual_arm(index, argument, dwells):
    cells = len(dwells) * RESIDUAL_CELLS
    visit, cell = divmod(index, cells)
    visit ^= argument != 2
    if visit:
        cell = cells - 1 - cell
    dwell, cohort = divmod(cell, RESIDUAL_CELLS)
    mode, arm = divmod(cohort, SUCCESSOR_CELLS)
    return visit, arm // 4, arm & 1, arm >> 1 & 1, dwells[dwell], RESIDUAL_STORES[mode]


def successor_count(gaps):
    return len(PRECURSORS) * (2 * len(gaps) + 1) * SUCCESSOR_CELLS


def elapsed(start, end):
    return (end - start) & MASK


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PPH1 header")
    h = HEADER.unpack_from(raw)
    magic, version, argument, count, expected, stride, flags = h[:7]
    row_format = ROWS.get(version)
    if magic != 0x50504831 or not row_format or stride != row_format.size:
        raise ValueError("Invalid PPH1 header")
    header_size = HEADER.size
    test_id, copied_finish = ID, 0
    first_rows = 2 * FIRST_VISIT
    dwells = ()
    if version == 3:
        header_size += EXTENSION.size
        if len(raw) < header_size:
            raise ValueError("Truncated PPH1 extension")
        test_id, copied_finish = EXTENSION.unpack_from(raw, HEADER.size)
    expected_counts = (LEGACY_DEFAULT, 2 * LEGACY_DEFAULT, 2 * LEGACY_DEFAULT)
    if version >= 2:
        expected_counts = (LEGACY_DEFAULT + SPACING_AT_ONE_AGE, *expected_counts[1:],
                           2 * SPACING_AT_ONE_AGE, 2 * SPACING_AT_ONE_AGE)
    if version == 3:
        expected_counts += (successor_count(POST_GAPS),) * 2
    if test_id == COMPANION:
        expected_counts = (successor_count(DEFAULT_GAPS),)
    elif test_id == FIRST_FETCH:
        # The initial #2852 Default packets only contained the original matrix.
        default_rows = first_rows if argument == 0 and expected == first_rows else (
            first_rows + 2 * len(RESIDUAL_DWELLS[0]) * RESIDUAL_CELLS)
        expected_counts = (default_rows, first_rows, *(2 * len(RESIDUAL_DWELLS[a]) * RESIDUAL_CELLS for a in (2, 3)))
        if argument >= 2:
            first_rows = 0
        if expected > first_rows:
            dwells = RESIDUAL_DWELLS.get(argument, ())
    elif test_id != ID:
        raise ValueError("Unknown PPH1 test ID")
    if argument >= len(expected_counts):
        raise ValueError("Unknown PPH1 profile")
    if expected != expected_counts[argument] or count > expected or len(raw) != header_size + count * stride:
        raise ValueError("Invalid PPH1 packet length")
    seen = set()
    rows = []
    successor_run = test_id == COMPANION or argument in (5, 6)
    first_run = test_id == FIRST_FETCH
    gaps = DEFAULT_GAPS if test_id == COMPANION else POST_GAPS
    for index, r in enumerate(row_format.iter_unpack(raw[header_size:])):
        visit, lead, requested, replace, spacing, conflict, posted, error, cycles, prefix, phase, ri_before = r[:12]
        gap, successor = r[47:49] if version == 3 else (0, 0)
        residual = first_run and index >= first_rows
        hot_stores = gap if residual else None
        if residual:
            gap = 0
        sweep = argument in (3, 4) or (version >= 2 and argument == 0 and index >= LEGACY_DEFAULT)
        sweep = sweep and not successor_run and not first_run
        if version == 1:
            if max(spacing, posted) > 1:
                raise ValueError("Invalid legacy PPH1 arm")
            spacing *= 128
            posted *= 2
        valid_spacings = dwells if residual else PRECURSORS if successor_run or first_run else (
            SPACINGS if sweep else (0, 128))
        leads = (384, 1024) if argument and not successor_run and not first_run else (384,)
        if (visit > 1 or lead not in leads or
                requested >= 6 or phase >= 6 or replace > 1 or spacing not in valid_spacings):
            raise ValueError("Invalid PPH1 arm")
        valid_posts = (0, 1) if successor_run or residual else range(3) if sweep or first_run else (0, 2)
        if conflict > (0 if sweep or successor_run or residual else 1) or posted not in valid_posts:
            raise ValueError("Invalid PPH1 arm")
        if successor_run:
            if visit != (argument == 6) or successor not in (1, 2, 3) or gap not in gaps or (successor == 3 and gap):
                raise ValueError("Invalid PPH1 successor arm")
        elif residual:
            if successor != 6 or (visit, requested, replace, posted, spacing, hot_stores) != residual_arm(
                    index - first_rows, argument, dwells):
                raise ValueError("Invalid PPH1 hot-store residual arm")
        elif first_run:
            order, cell = divmod(index, FIRST_VISIT)
            order ^= argument == 0
            if order:
                cell = FIRST_VISIT - 1 - cell
            group, arm = divmod(cell, SUCCESSOR_CELLS)
            expected_arm = order, arm // 4, arm & 1, (arm >> 1) & 1, group % 2 + 4
            if (visit, requested, replace, conflict, successor) != expected_arm or gap or (
                    spacing, posted) != FIRST_CONDITIONS[group // 2]:
                raise ValueError("Invalid PPH1 first-fetch arm")
        elif successor or gap:
            raise ValueError("Unexpected PPH1 successor fields")
        key = sweep, visit, lead, requested, replace, spacing, conflict, posted, successor, gap, hot_stores
        if key in seen:
            raise ValueError("Duplicate PPH1 arm")
        seen.add(key)
        counts = r[13:19]
        near, launch, slot, edge_lo, edge_hi, gate, ri = r[19:26]
        near_to_launch = 5 + spacing
        near_slot = r[45] if sweep or successor_run or first_run else None
        if near_slot is not None:
            near_delta = elapsed(near, near_slot)
            half = (near_delta - 1 + near_to_launch) & 1
            if not error and (near_delta not in (1, 2) or
                              elapsed(near, launch) != (near_delta - 1 + near_to_launch) // 2):
                raise ValueError("Invalid PPH1 precursor branch-slot stamp")
        else:
            half = 1 + near_to_launch // 2 - elapsed(near, launch)
        if not error and (half not in (0, 1) or phase != (2 * (elapsed(r[12], launch) % 3) + half) % 6):
            raise ValueError("Invalid PPH1 launch phase")
        admission = r[46] if successor == 3 else None
        rows.append(dict(visit=visit, lead=lead, requested=requested, replace=bool(replace), settled=spacing == 128,
                         sweep=sweep, spacing=spacing, conflict=bool(conflict), posted=posted,
                         gap=gap, successor=SUCCESSORS[successor], admission=admission,
                         admission_count=elapsed(launch, admission) if admission is not None else None,
                         flags=error, cycles=cycles, prefix=prefix,
                         phase=phase, half=half, counts=counts, near=near, near_slot=near_slot, launch=launch, slot=slot,
                         edge=[edge_lo, edge_hi], gate=gate, ri=[ri_before, ri],
                         aperture=[elapsed(edge_hi, launch), elapsed(edge_lo, launch)],
                         prefix_aperture=[elapsed(edge_hi, counts[2]), elapsed(edge_lo, counts[2])],
                         slot_count=elapsed(launch, slot), destination_count=elapsed(slot, counts[3]),
                         tags=[r[26:31], r[31:36]], primes=r[36:39], backing=r[39:43], marker=r[43], done=r[44]))
        if first_run:
            rows[-1]["sink_status"] = r[46]
        if residual:
            rows[-1]["hot_stores"] = hot_stores
    return dict(sha256=sha256(raw).hexdigest(), version=version, argument=argument, complete=count,
                expected=expected, flags=flags, test_id=test_id, copied_finish=copied_finish,
                pcs=dict(zip(("runner", "settle", "launch", "slots", "entry", "follower", "destination", "stamp"),
                             h[7:15])),
                data=dict(zip(("demand", "victim", "precursor", "precursor_victim", "sink"), h[15:20])),
                primes=h[20:24], ri=h[24:26], vi=h[26:32], origin=h[32], ticks=h[33], rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError("Incomplete or failing PPH1 capture")


def opening(rows):
    lo = max(row["aperture"][0] for row in rows)
    hi = min(row["aperture"][1] for row in rows)
    return [lo, hi] if lo <= hi and len({row["phase"] for row in rows}) == 1 else None


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"] and not row["sweep"] and row["successor"] == "original":
            group = groups[row["visit"], row["lead"], row["phase"]]
            group.setdefault((row["replace"], row["settled"], row["conflict"], row["posted"]), []).append(row)
    # Each quartet holds the other two axes fixed and compares posting
    # against one precursor or sink treatment at the realized phase.
    names = ("replacement", "settling", "sink")
    for (visit, lead, phase), arms in sorted(groups.items()):
        for axis, name in enumerate(names):
            other = [i for i in range(3) if i != axis]
            for fixed in product((False, True), repeat=2):
                key = [False] * 3
                for index, value in zip(other, fixed):
                    key[index] = value
                keys = [(*key, 0), (*key, 2)]
                key[axis] = True
                keys.extend(((*key, 0), (*key, 2)))
                if not all(k in arms for k in keys):
                    continue
                for rows in product(*(arms[k] for k in keys)):
                    yield compare(rows, visit, lead, phase, name, dict(zip((names[i] for i in other), fixed)))


def spacing_contrasts(packet):
    groups = defaultdict(lambda: defaultdict(list))
    for row in packet["rows"]:
        if row["sweep"] and not row["flags"]:
            group = groups[row["visit"], row["lead"], row["spacing"], row["phase"]]
            group[row["replace"], row["posted"]].append(row)
    for (visit, lead, spacing, phase), arms in sorted(groups.items()):
        for before, after in ((0, 1), (0, 2), (1, 2)):
            keys = ((False, before), (False, after), (True, before), (True, after))
            for rows in product(*(arms[key] for key in keys)):
                result = compare(rows, visit, lead, phase, "replacement",
                                 dict(spacing=spacing, before=before, after=after))
                if result["aperture"] is not None:
                    yield result


def successor_contrasts(packet):
    groups = defaultdict(lambda: defaultdict(list))
    for row in packet["rows"]:
        if row["successor"] in ("cold", "resident", "admission") and not row["flags"]:
            key = row["visit"], row["lead"], row["spacing"], row["gap"], row["successor"], row["phase"]
            groups[key][row["replace"], row["posted"]].append(row)
    for (visit, lead, spacing, gap, successor, phase), arms in sorted(groups.items()):
        for rows in product(*(arms[key] for key in ((False, 0), (False, 1), (True, 0), (True, 1)))):
            if opening(rows) is None:
                continue
            result = compare(rows, visit, lead, phase, "replacement", dict(spacing=spacing, gap=gap, successor=successor))
            for field in ("slot_count", "destination_count", "admission_count"):
                samples = [row[field] for row in rows]
                if all(sample is not None for sample in samples):
                    a, b, c, d = samples
                    result[field] = dict(values=samples, interaction=(d - c) - (b - a))
            yield result


def successor_crossover(contrasts):
    groups = defaultdict(lambda: defaultdict(list))
    for row in contrasts:
        arm = row["fixed"]
        key = row["visit"], row["lead"], arm["spacing"], arm["gap"], row["phase"]
        groups[key][arm["successor"]].append(row)
    for (visit, lead, spacing, gap, phase), arms in sorted(groups.items()):
        for cold, resident in product(arms["cold"], arms["resident"]):
            lo = max(cold["aperture"][0], resident["aperture"][0])
            hi = min(cold["aperture"][1], resident["aperture"][1])
            if lo <= hi:
                yield dict(visit=visit, lead=lead, phase=phase, spacing=spacing, gap=gap, aperture=[lo, hi],
                           cold=cold["interaction"], resident=resident["interaction"],
                           cold_minus_resident=cold["interaction"] - resident["interaction"],
                           requested=[cold["requested"], resident["requested"]])


def compare(rows, visit, lead, phase, axis, fixed):
    a, b, c, d = (r["cycles"] for r in rows)
    return dict(visit=visit, lead=lead, phase=phase, axis=axis, fixed=fixed, aperture=opening(rows),
                requested=[row["requested"] for row in rows],
                cycles=[a, b, c, d], baseline_change=c - a, posted_change=d - b,
                posting_base=b - a, posting_treatment=d - c, interaction=(d - c) - (b - a))


def first_fetch_differences(packet):
    if packet["test_id"] != FIRST_FETCH:
        return
    groups = defaultdict(lambda: defaultdict(list))
    for row in packet["rows"]:
        if not row["flags"]:
            key = tuple(row[k] for k in ("visit", "spacing", "posted", "conflict", "successor", "phase"))
            groups[(*key, row.get("hot_stores", -1))][row["replace"]].append(row)
    for key, pair in sorted(groups.items()):
        for hot, dirty in product(pair[False], pair[True]):
            aperture = opening((hot, dirty))
            if aperture is not None:
                visit, spacing, posted, conflict, successor, phase, hot_stores = key
                contrast = dict(visit=visit, spacing=spacing, posted=posted, conflict=conflict, successor=successor,
                                phase=phase, requested=[hot["requested"], dirty["requested"]], aperture=aperture,
                                hot=hot["cycles"], dirty=dirty["cycles"],
                                dirty_minus_hot=dirty["cycles"] - hot["cycles"])
                if hot_stores >= 0:
                    contrast["hot_stores"] = hot_stores
                yield contrast


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    opts = parser.parse_args()
    try:
        packet = decode(opts.packet.read_bytes())
        if opts.check:
            check(packet)
        packet["contrasts"] = list(contrasts(packet))
        packet["spacing_contrasts"] = list(spacing_contrasts(packet))
        packet["successor_contrasts"] = list(successor_contrasts(packet))
        packet["successor_crossover"] = list(successor_crossover(packet["successor_contrasts"]))
        if packet["test_id"] == FIRST_FETCH:
            packet["first_fetch_differences"] = list(first_fetch_differences(packet))
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
