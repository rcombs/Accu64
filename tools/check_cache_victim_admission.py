#!/usr/bin/env python3
"""Check fixed-admission cached reads and the signed dirty/cold interaction."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_walk import HEADER, PLACEMENTS as BUFFER_PLACEMENTS, VI_NAMES, count_delta, edge, quiet, sound
else:
    from check_cache_victim_walk import HEADER, PLACEMENTS as BUFFER_PLACEMENTS, VI_NAMES, count_delta, edge, quiet, sound

ROW = struct.Struct(">37I")
HISTORY_ROW = struct.Struct(">42I")
VISITS, PLACEMENTS, AUDIO, VICTIMS, DEMANDS = range(2), ("near_primary", "near_victim"), (
    "empty", "queued"), ("clean", "dirty"), ("cold", "hot")
GAPS = (28, 36, 48, 192)
HISTORIES = ("hot_intervening", "cold_intervening")
HISTORY_PLACEMENTS = (*PLACEMENTS, "third_row")
KEYS = ("visit", "placement", "audio", "victim", "demand", "gap")
HISTORY_KEYS = (KEYS[0], "history", *KEYS[1:])
DEMAND_OFFSETS = {"near_primary": 0x2300, "near_victim": 0x300, "third_row": 0x4300}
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
    if "refill" in rows[0]:
        refill_phase = intersection([row["refill"]["beam_phase"] for row in rows])
        result.update(refill_phase=refill_phase, matched=result["matched"] and refill_phase is not None)
    return result


def valid_audio(before, after, queued):
    status = BUSY if queued else 0
    start, end = before["length"], after["length"]
    return (all(s["status"] & FIFO == status and s["confirmed"] & FIFO == status
                and bool(s["mi"] & MI_AI) == queued for s in (before, after))
            and not (start | end) & 7 and (0 < end <= start <= 512 if queued else start == end == 0))


def read_row(words, key, version, arena):
    placement, audio, victim, _, gap = key[-5:]
    failed, *rest = words
    launch, anchor = edge(rest[:4]), edge(rest[4:8])
    submit = list(rest[8:10])
    before, after = sound(rest[10:17]), sound(rest[17:24])
    incoming, demand, trigger, deadline, issue, returned, start, end, value, observed = rest[24:34]
    backing_before, backing_after = rest[-2:]
    age, primary_count, demand_count = count_delta(start, returned), count_delta(returned, issue), count_delta(end, start)
    if (failed or (incoming, demand) != (arena + 0x2180, arena + DEMAND_OFFSETS[placement]) or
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
    labels = HISTORY_KEYS if version == 2 else KEYS
    row = dict(zip(labels, key, strict=True), addresses=[incoming, demand], stamps=[issue, returned, start, end],
                deadlines=[trigger, deadline], launch=launch, anchor=anchor, submit=submit, before=before, after=after,
                primary_count=primary_count, demand_count=demand_count, primary_return_to_demand=age,
                demand_lateness=count_delta(start, deadline), beam_phase=relative(start, anchor["count"]),
                pcm_age=relative(start, submit) if queued else None, loaded=[value, observed],
                backing=[backing_before, backing_after])
    if version == 2:
        address, target, first, last, loaded = rest[34:39]
        service = count_delta(last, first)
        if (address != arena + 0x4200 or loaded != UPDATED or count_delta(deadline, target) != 96
                or not 0 <= count_delta(first, target) < 256 or count_delta(first, returned) < 0
                or not 0 < service < 256 or count_delta(start, last) < 0):
            raise ValueError(f"{key}: intervening load chronology or data")
        row["refill"] = dict(address=address, deadline=target, count=[first, last], loaded=loaded,
                             service=service, beam_phase=relative(first, anchor["count"]),
                             primary_return_to_issue=count_delta(first, returned),
                             return_to_demand=count_delta(start, last))
    return row


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated fixed-admission packet")
    header = HEADER.unpack_from(raw)
    version = header[1]
    if version not in (1, 2):
        raise ValueError(f"Unknown fixed-admission packet version {version}")
    layout = HISTORY_ROW if version == 2 else ROW
    count, remainder = divmod(len(raw) - HEADER.size, layout.size)
    if remainder or count not in ((96,) if version == 2 else (64, 128)):
        raise ValueError(f"Unexpected fixed-admission packet size {len(raw)}")
    if (header[:5] != (0x43564144, version, 1, 0, 1) or header[5:7] != (count, 1)
            or header[7:11] not in BUFFER_PLACEMENTS or header[11]):
        raise ValueError(f"Setup {header[3]:#x}, {header[5]}/{count} arms")
    _, arena, _, scan = header[7:11]
    vi = dict(zip(VI_NAMES, header[12:26], strict=True))
    if ([vi[k] for k in ("control", "origin", "width", "h_start", "v_start", "v_sync", "h_sync", "leap")] !=
            [0x13016, scan, 320, 0, 0x002501ff, 525, 3093, 0x0c150c15]
            or not quiet(header[26:30]) or not quiet(header[30:])):
        raise ValueError("VI geometry or parked device guard")
    placements = HISTORY_PLACEMENTS if version == 2 else PLACEMENTS[:count // 64]
    histories = (HISTORIES,) if version == 2 else ()
    gaps = (192,) if version == 2 else GAPS
    keys = product(VISITS, *histories, placements, AUDIO, VICTIMS, DEMANDS, gaps)
    rows = {key: read_row(words, key, version, arena)
            for key, words in zip(keys, layout.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(sha256=sha256(raw).hexdigest(), vi=vi, device_status=list(header[26:]),
                version=version, placements=placements, gaps=gaps, rows=rows)


def visit_modes(data):
    return product(VISITS, HISTORIES) if data["version"] == 2 else ((v,) for v in VISITS)


def cohorts(data):
    rows = data["rows"]
    groups = {}
    for prefix, placement, audio, gap in product(visit_modes(data), data["placements"], AUDIO, data["gaps"]):
        key = (*prefix, placement, audio, gap)
        arms = [rows[(*prefix, placement, audio, victim, demand, gap)] for victim, demand in product(VICTIMS, DEMANDS)]
        clean_cold, clean_hot, dirty_cold, dirty_hot = [r["demand_count"] for r in arms]
        cold = dirty_cold - clean_cold
        hot = dirty_hot - clean_hot
        labels = (HISTORY_KEYS if len(prefix) == 2 else KEYS)[:-3] + ("gap",)
        groups[key] = dict(zip(labels, key, strict=True), opening=alignment(arms),
                           cold_dirty_minus_clean=cold, hot_dirty_minus_clean=hot, dirty_cold_interaction=cold - hot)
        if "refill" in arms[0]:
            groups[key]["absolute_demand_count"] = [
                dict(victim=r["victim"], demand=r["demand"], count=r["demand_count"],
                     primary_return_to_demand=r["primary_return_to_demand"], refill_count=r["refill"]["service"])
                for r in arms]
    return groups


def placement_contrasts(data, groups):
    if len(data["placements"]) < 2:
        return {}
    result = {}
    pairs = (("victim_minus_primary", "near_victim", "near_primary"),)
    if data["version"] == 2:
        pairs += (("third_minus_primary", "third_row", "near_primary"),
                  ("third_minus_victim", "third_row", "near_victim"))
    for prefix, audio, gap in product(visit_modes(data), AUDIO, data["gaps"]):
        for field, moved, control in pairs:
            arms = [data["rows"][(*prefix, place, audio, victim, demand, gap)]
                    for place, victim, demand in product((control, moved), VICTIMS, DEMANDS)]
            before, after = [groups[(*prefix, place, audio, gap)]["dirty_cold_interaction"]
                             for place in (control, moved)]
            key = (*prefix, audio, gap)
            contrast = dict(visit=prefix[0], audio=audio, gap=gap, opening=alignment(arms), **{field: after - before})
            if data["version"] == 2:
                key = (*key, field)
                contrast["history"] = prefix[1]
            result[key] = contrast
    return result


def history_contrasts(data, groups):
    if data["version"] != 2:
        return {}
    result = {}
    for visit, placement, audio, gap in product(VISITS, data["placements"], AUDIO, data["gaps"]):
        arms = [data["rows"][visit, history, placement, audio, victim, demand, gap]
                for history, victim, demand in product(HISTORIES, VICTIMS, DEMANDS)]
        hot_load, refill = [groups[visit, h, placement, audio, gap]["dirty_cold_interaction"] for h in HISTORIES]
        result[visit, placement, audio, gap] = dict(visit=visit, placement=placement, audio=audio, gap=gap,
                                                   opening=alignment(arms), refill_minus_hot_intervening=refill - hot_load)
    return result


def compare(data, reference, groups, other_groups):
    if (data["version"], data["placements"]) != (reference["version"], reference["placements"]):
        raise ValueError("A reference comparison requires the same placement matrix")
    intervals = []
    for key, row in data["rows"].items():
        ref = reference["rows"][key]
        signed = {k: row[k] - ref[k] for k in ("primary_count", "demand_count", "primary_return_to_demand")}
        if "refill" in row:
            signed["refill_count"] = row["refill"]["service"] - ref["refill"]["service"]
        keys = HISTORY_KEYS if data["version"] == 2 else KEYS
        intervals.append(dict(zip(keys, key, strict=True), opening=alignment((row, ref)), signed=signed))
    interactions = [
        dict({k: group[k] for k in (*KEYS[:3], "gap", "history") if k in group},
             interactions_matched_in_each=(
                 group["opening"]["matched"] and other_groups[key]["opening"]["matched"]),
             signed=group["dirty_cold_interaction"] - other_groups[key]["dirty_cold_interaction"])
        for key, group in groups.items()]
    def signed_contrasts(left, right, field):
        values = []
        for key, row in left.items():
            peer = right[key]
            values.append(dict(row, reference=peer[field], signed=row[field] - peer[field],
                               matched_in_each=row["opening"]["matched"] and peer["opening"]["matched"]))
        return values

    result = dict(intervals=intervals, interactions=interactions)
    if data["version"] == 2:
        here = placement_contrasts(data, groups)
        there = placement_contrasts(reference, other_groups)
        result["placement_contrasts"] = []
        for metric in ("victim_minus_primary", "third_minus_primary", "third_minus_victim"):
            arms = {key: value for key, value in here.items() if key[-1] == metric}
            result["placement_contrasts"].extend(signed_contrasts(arms, there, metric))
        result["history_contrasts"] = signed_contrasts(history_contrasts(data, groups),
                                                       history_contrasts(reference, other_groups),
                                                       "refill_minus_hot_intervening")
    return result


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
    reference_histories = [history_contrasts(ref, g) for ref, g in zip(refs, reference_groups, strict=True)]
    for observed, references, field in (
        (groups, reference_groups, "dirty_cold_interaction"),
        (placements, reference_placements, "victim_minus_primary" if data["version"] == 1 else None),
        (history_contrasts(data, groups), reference_histories, "refill_minus_hot_intervening"),
    ):
        for key, result in observed.items():
            metric = field or key[-1]
            peers = [ref[(visit, *key[1:])] for ref in references for visit in VISITS]
            band = [r[metric] for r in peers if r["opening"]["matched"]]
            if band and result["opening"]["matched"] and not min(band) <= result[metric] <= max(band):
                issues.append(f"{key}: {metric} outside the matched console band")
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
                      placement_contrasts=list(placement.values()), history_contrasts=list(history_contrasts(report, groups).values()),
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
