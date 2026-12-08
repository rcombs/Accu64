#!/usr/bin/env python3
"""Check fixed-admission cached reads and the signed dirty/cold interaction."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_walk import HEADER, VI_NAMES, count_delta, edge, quiet, sound
else:
    from check_cache_victim_walk import HEADER, VI_NAMES, count_delta, edge, quiet, sound

ROW = struct.Struct(">37I")
VISITS, PLACEMENTS, AUDIO, VICTIMS, DEMANDS = range(2), ("near_primary", "near_victim"), (
    "empty", "queued"), ("clean", "dirty"), ("cold", "hot")
GAPS = (28, 36, 48, 192)
KEYS = ("visit", "placement", "audio", "victim", "demand", "gap")
ARENA, PCM, SCAN, CODE = 0x80050000, 0x4c040, 0x26800, 0x80058000
ADDRESSES = {"near_primary": ARENA + 0x2300, "near_victim": ARENA + 0x300}
GUARD, UPDATED = 0x2784b6d1, 0xac1d611e
FIFO, BUSY, MI_AI = 0xc0000000, 0x40000000, 4


def relative(stamp, bracket):
    return [count_delta(stamp, bound) for bound in reversed(bracket)]


def intersection(intervals):
    low = max(a for a, _ in intervals)
    high = min(b for _, b in intervals)
    return [low, high] if low <= high else None


def alignment(rows):
    beam = intersection([row["beam_phase"] for row in rows])
    result = dict(beam=beam, matched=beam is not None)
    if rows[0]["audio"] == "queued":
        lengths = sorted({row["before"]["length"] for row in rows})
        ages = intersection([row["pcm_age"] for row in rows])
        result.update(pcm_age=ages, ai_lengths=lengths,
                      matched=beam is not None and ages is not None and len(lengths) == 1)
    return result


def valid_audio(before, after, queued):
    status = BUSY if queued else 0
    start, end = before["length"], after["length"]
    return (all(s["status"] & FIFO == status and s["confirmed"] & FIFO == status
                and bool(s["mi"] & MI_AI) == queued for s in (before, after))
            and not (start | end) & 7 and (0 < end <= start <= 512 if queued else start == end == 0))


def read_row(words, key):
    visit, placement, audio, victim, temperature, gap = key
    failed, *rest = words
    launch, anchor = edge(rest[:4]), edge(rest[4:8])
    submit = list(rest[8:10])
    before, after = sound(rest[10:17]), sound(rest[17:24])
    incoming, demand, trigger, deadline, issue, returned, start, end, value, observed = rest[24:34]
    backing_before, backing_after = rest[34:]
    age, primary_count, demand_count = count_delta(start, returned), count_delta(returned, issue), count_delta(end, start)
    if (failed or (incoming, demand) != (ARENA + 0x2180, ADDRESSES[placement]) or
            (value, observed, backing_after) != (GUARD, GUARD, UPDATED) or
            not (backing_before == UPDATED or victim == "dirty" and backing_before == GUARD)):
        raise ValueError(f"{key}: address, data, guard or backing witness ({failed:#x})")
    for sample, target in ((launch, 104), (anchor, 116)):
        if ([sample[k] & 0x3fe for k in ("previous", "current")] != [target - 2, target]
                or not 0 < count_delta(*reversed(sample["count"])) < 256):
            raise ValueError(f"{key}: VI edge")
    if (count_delta(deadline, anchor["count"][1]) != 1040 or count_delta(deadline, trigger) != gap or
            not 0 <= count_delta(issue, trigger) < 256 or not 0 <= count_delta(start, deadline) < 256 or
            min(age, count_delta(issue, before["count"][1]), count_delta(after["count"][0], end),
                count_delta(submit[1], submit[0])) < 0 or
            not 0 < primary_count < 256 or not 0 < demand_count < 256):
        raise ValueError(f"{key}: Count chronology")
    queued = audio == "queued"
    if before["beam"] & 0x3fe != 116 or after["beam"] & 0x3fe != 116 or not valid_audio(before, after, queued):
        raise ValueError(f"{key}: outer beam or AI state")
    return dict(zip(KEYS, key, strict=True), addresses=[incoming, demand], stamps=[issue, returned, start, end],
                deadlines=[trigger, deadline], launch=launch, anchor=anchor, submit=submit, before=before, after=after,
                primary_count=primary_count, demand_count=demand_count, primary_return_to_demand=age,
                demand_lateness=count_delta(start, deadline), beam_phase=relative(start, anchor["count"]),
                pcm_age=relative(start, submit) if queued else None, loaded=[value, observed],
                backing=[backing_before, backing_after])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated fixed-admission packet")
    count, remainder = divmod(len(raw) - HEADER.size, ROW.size)
    if remainder or count not in (64, 128):
        raise ValueError(f"Unexpected fixed-admission packet size {len(raw)}")
    header = HEADER.unpack_from(raw)
    if (header[:5] != (0x43564144, 1, 1, 0, 1)
            or header[5:12] != (count, 1, CODE, ARENA, PCM, SCAN, 0)):
        raise ValueError(f"Setup {header[3]:#x}, {header[5]}/{count} arms")
    vi = dict(zip(VI_NAMES, header[12:26], strict=True))
    if ([vi[k] for k in ("control", "origin", "width", "h_start", "v_start", "v_sync", "h_sync", "leap")] !=
            [0x13016, SCAN, 320, 0, 0x002501ff, 525, 3093, 0x0c150c15]
            or not quiet(header[26:30]) or not quiet(header[30:])):
        raise ValueError("VI geometry or parked device guard")
    placements = PLACEMENTS[:count // 64]
    keys = product(VISITS, placements, AUDIO, VICTIMS, DEMANDS, GAPS)
    rows = {key: read_row(words, key) for key, words in zip(keys, ROW.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(sha256=sha256(raw).hexdigest(), vi=vi, device_status=list(header[26:]),
                placements=placements, rows=rows)


def cohorts(data):
    rows = data["rows"]
    groups = {}
    for key in product(VISITS, data["placements"], AUDIO, GAPS):
        visit, placement, audio, gap = key
        arms = [rows[visit, placement, audio, victim, demand, gap] for victim, demand in product(VICTIMS, DEMANDS)]
        clean_cold, clean_hot, dirty_cold, dirty_hot = [r["demand_count"] for r in arms]
        cold = dirty_cold - clean_cold
        hot = dirty_hot - clean_hot
        groups[key] = dict(zip(("visit", "placement", "audio", "gap"), key, strict=True),
                           opening=alignment(arms), cold_dirty_minus_clean=cold,
                           hot_dirty_minus_clean=hot, dirty_cold_interaction=cold - hot)
    return groups


def placement_contrasts(data, groups):
    if len(data["placements"]) != 2:
        return {}
    result = {}
    for visit, audio, gap in product(VISITS, AUDIO, GAPS):
        arms = [data["rows"][visit, place, audio, victim, demand, gap]
                for place, victim, demand in product(PLACEMENTS, VICTIMS, DEMANDS)]
        near_primary, near_victim = [groups[visit, place, audio, gap]["dirty_cold_interaction"]
                                    for place in PLACEMENTS]
        result[visit, audio, gap] = dict(visit=visit, audio=audio, gap=gap, opening=alignment(arms),
                                       victim_minus_primary=near_victim - near_primary)
    return result


def compare(data, reference, groups, other_groups):
    if data["placements"] != reference["placements"]:
        raise ValueError("A reference comparison requires the same placement matrix")
    intervals = []
    for key, row in data["rows"].items():
        ref = reference["rows"][key]
        intervals.append(dict(zip(KEYS, key, strict=True), opening=alignment((row, ref)),
                              signed={k: row[k] - ref[k] for k in
                                      ("primary_count", "demand_count", "primary_return_to_demand")}))
    interactions = [
        dict(visit=key[0], placement=key[1], audio=key[2], gap=key[3],
             interactions_matched_in_each=(
                 group["opening"]["matched"] and other_groups[key]["opening"]["matched"]),
             signed=group["dirty_cold_interaction"] - other_groups[key]["dirty_cold_interaction"])
        for key, group in groups.items()]
    return dict(intervals=intervals, interactions=interactions)


def reference_issues(data, groups, placements, refs):
    """Use repeated same-schedule console bands and report aperture matching separately."""
    issues = []
    for key, row in data["rows"].items():
        peers = [ref["rows"][(visit, *key[1:])] for ref in refs for visit in VISITS]
        for field in ("primary_return_to_demand", "demand_count"):
            values = [r[field] for r in peers]
            if not min(values) <= row[field] <= max(values):
                issues.append(f"{key}: {field} outside the reciprocal console band")
        if row["backing"][0] not in {r["backing"][0] for r in peers}:
            issues.append(f"{key}: pre-eviction backing visibility differs from the console")
    reference_groups = [cohorts(ref) for ref in refs]
    reference_placements = [placement_contrasts(ref, g) for ref, g in zip(refs, reference_groups, strict=True)]
    for observed, references, field in (
        (groups, reference_groups, "dirty_cold_interaction"),
        (placements, reference_placements, "victim_minus_primary"),
    ):
        for key, result in observed.items():
            peers = [ref[(visit, *key[1:])] for ref in references for visit in VISITS]
            band = [r[field] for r in peers if r["opening"]["matched"]]
            if band and result["opening"]["matched"] and not min(band) <= result[field] <= max(band):
                issues.append(f"{key}: {field} outside the matched console band")
    return issues


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true", help="require the reciprocal console bands")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    if args.check_reference and len(args.reference) < 2:
        cli.error("--check-reference requires two independent cold reference packets")
    try:
        report = decode(args.packet.read_bytes())
        groups = cohorts(report)
        placement = placement_contrasts(report, groups)
        refs = [decode(path.read_bytes()) for path in args.reference]
        if args.check_reference and len({ref["sha256"] for ref in refs}) < 2:
            raise ValueError("Reference packets must come from distinct captures")
        result = dict(report, rows=list(report["rows"].values()), interactions=list(groups.values()),
                      placement_contrasts=list(placement.values()),
                      reference={r["sha256"]: compare(report, r, groups, cohorts(r)) for r in refs})
        result["reference_issues"] = reference_issues(report, groups, placement, refs) if refs else []
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n")
        print(f"{len(report['rows'])} functional arms, "
              f"{sum(g['opening']['matched'] for g in groups.values())}/{len(groups)} matched interactions, "
              f"{sum(g['opening']['matched'] for g in placement.values())}/{len(placement)} matched placements")
        if result["reference_issues"]:
            print(f"{len(result['reference_issues'])} reference differences")
            if args.check_reference:
                raise ValueError("\n".join(result["reference_issues"][:12]))
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
