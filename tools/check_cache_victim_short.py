#!/usr/bin/env python3
"""Verify #1362 and retain signed, phase-matched cache refill contrasts."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_admission import intersection, relative, valid_audio
    from .check_cache_victim_walk import VI_NAMES, count_delta, edge, quiet, sound
else:
    from check_cache_victim_admission import intersection, relative, valid_audio
    from check_cache_victim_walk import VI_NAMES, count_delta, edge, quiet, sound

HEADER = struct.Struct(">24I")
ROW = struct.Struct(">54I")
RETOUCH_ROW = struct.Struct(">59I")
MAGIC = 0x43565331
BASES = (0x430000, 0x530000)
PLACES = {"incoming_page": 0x2300, "victim_page": 0x0300,
          "third_page": 0x4300, "third_page_other_region": 0x4300}
GAPS = (26, 36, 52, 192)
GAP_PROGRAMS = {
    1: tuple((gap, 0) for gap in GAPS),
    2: tuple((gap, 0) for gap in (24, 25, 26, 27, 28, 32, 33, 34, 35, 36, 37, 38, 52, 192)),
    3: ((24, 0), (25, 0), (26, 0), (27, 0), (28, 0), (36, 0), (37, 0), (52, 0), (192, 0),
        (33, 1), (34, 1), (35, 1), (36, 1), (37, 1),
        (33, 2), (34, 2), (36, 2), (37, 2)),
    4: ((24, 0), (25, 0), (26, 0), (27, 0), (28, 0), (36, 0), (37, 0), (52, 0), (192, 0),
        (31, 1), (32, 1), (33, 1), (34, 1), (35, 1), (36, 1), (37, 1), (38, 1), (39, 1)),
}
GAP_PROGRAMS[5] = GAP_PROGRAMS[4]
GAP_PROGRAMS[6] = ((27, 0), (192, 0), *((gap, 1) for gap in range(31, 40)))
TOUCH_ROWS = ("old", "incoming", "unrelated")
TOUCH_AGE = 736
UNRELATED = 0x746AF0
REGION_PLACES = ("split_predecessor", "same_predecessor_region")
REGION_TUPLES = {
    0x5BAAF0: ((0x606AF0, 0x5BAAF0, 0x4AAC80), (0x506AF0, 0x5BAAF0, 0x4AAC80)),
    0x606AF0: ((0x5BAAF0, 0x606AF0, 0x4AAC80), (0x6BAAF0, 0x606AF0, 0x4AAC80)),
}
ANCHORS = (26, 27, 34, 37)
THIRD_PAGES = ("third_page", "third_page_other_region")
VISITS, FLAGS = range(2), (False, True)
KEY_NAMES = ("visit", "region", "placement", "dirty", "hot", "gap", "cadence")
TIMINGS = ("primary_count", "demand_count", "start_separation", "after_primary_return",
           "demand_lateness")
GUARD, MARKER, OLD_WORD = 0x2784B6D1, 0xAC1D611E, 0x76438BE0


def key_fields(key):
    names = (*KEY_NAMES, "touch") if len(key) > len(KEY_NAMES) else KEY_NAMES
    return dict(zip(names, key, strict=True))


def witness_key(row):
    names = (*KEY_NAMES, "touch") if "touch" in row else KEY_NAMES
    return {k: row[k] for k in names}


def tag(address):
    return ((address & 0x1FFFF000) >> 4) | 0x80


def read_row(words, key):
    _, region, placement, dirty, hot, gap, _, *touch = key
    failed = words[0]
    launch, anchor = edge(words[1:5]), edge(words[5:9])
    submit = list(words[9:11])
    before, after = sound(words[11:18]), sound(words[18:25])
    (old, incoming, demand, trigger, deadline, observed_dirty, observed_hot, prime,
     primary, returned, start, end, primary_data, demand_data, old_tag, pre_tag,
     new_tag, post_tag, backing_before, backing_after) = words[25:45]
    device_before, device_after, word_errors = words[45:49], words[49:53], words[53]
    primary_count = count_delta(returned, primary)
    demand_count = count_delta(end, start)
    separation = count_delta(start, primary)
    age = count_delta(start, returned)
    lateness = count_delta(start, deadline)
    if placement in REGION_PLACES:
        addresses = REGION_TUPLES[region][REGION_PLACES.index(placement)]
    else:
        destination = region ^ 0x100000 if placement == "third_page_other_region" else region
        addresses = (region + 0x180, region + 0x2180, destination + PLACES[placement])
    expected = tuple(0x80000000 | a for a in addresses)
    errors = []
    if (old, incoming, demand) != expected or (observed_dirty, observed_hot) != (dirty, hot):
        errors.append("geometry")
    if ([old_tag & 0xFFFFFF80, new_tag & 0xFFFFFF80, post_tag & 0xFFFFFF80] !=
            [tag(a) for a in (old, incoming, demand)] or
            (pre_tag & 0xFFFFFF80 != tag(demand) if hot else pre_tag & 0x80)):
        errors.append("tags")
    if (primary_data != (GUARD ^ (incoming & 0x1FFFFFFF)) or
            demand_data != (GUARD ^ (demand & 0x1FFFFFFF)) or word_errors or
            (backing_before, backing_after) != (OLD_WORD if dirty else MARKER, MARKER)):
        errors.append("data")
    if (any([b[k] & 0x3FE for k in ("previous", "current")] != [line - 2, line]
            or not 0 < count_delta(*reversed(b["count"])) < 256
            for b, line in ((launch, 104), (anchor, 116))) or
            any(s["beam"] & 0x3FE != 116 for s in (before, after))):
        errors.append("beam")
    if not quiet(device_before) or not quiet(device_after) or not valid_audio(before, after, True):
        errors.append("devices")
    if (count_delta(deadline, trigger) != gap or count_delta(deadline, anchor["count"][1]) != 1040 or
            not 0 <= count_delta(primary, trigger) < 16 or not 0 <= lateness < 128 or
            not 0 <= count_delta(trigger, prime) < 1040 or not 0 < primary_count < 128 or
            not 0 < demand_count < 128 or not 0 <= age < 256 or
            min(count_delta(prime, before["count"][1]), count_delta(after["count"][0], end),
                count_delta(submit[1], submit[0])) < 0):
        errors.append("chronology")
    retouch = {}
    if touch:
        address, target, lo, hi, value = words[54:]
        expected_touch = {"old": addresses[0], "incoming": addresses[1], "unrelated": UNRELATED}[touch[0]]
        if address != 0xA0000000 | expected_touch or value != GUARD ^ expected_touch:
            errors.append("retouch data")
        lead = count_delta(primary, hi)
        if (count_delta(target, anchor["count"][1]) != TOUCH_AGE or
                not 0 <= count_delta(lo, target) < 16 or not 0 < count_delta(hi, lo) < 128 or
                not 0 <= lead < 1040 or not 0 <= count_delta(lo, prime) < 1040):
            errors.append("retouch chronology")
        retouch = dict(retouch=dict(address=address, target=target, count=[lo, hi], value=value),
                       retouch_phase=relative(lo, anchor["count"]),
                       retouch_count=count_delta(hi, lo), retouch_to_primary=lead)
    return dict(key_fields(key), errors=errors, guest_errors=failed,
                valid=not errors and not failed, addresses=[old, incoming, demand],
                launch=launch, anchor=anchor, submit=submit, before=before, after=after,
                device_before=device_before, device_after=device_after, word_errors=word_errors,
                deadlines=[trigger, deadline], prime_end=prime, stamps=[primary, returned, start, end],
                primary_phase=relative(primary, anchor["count"]), demand_phase=relative(start, anchor["count"]),
                pcm_age=relative(start, submit), primary_count=primary_count, demand_count=demand_count,
                start_separation=separation, after_primary_return=age, demand_lateness=lateness,
                short=0 <= separation <= 64, loaded=[primary_data, demand_data],
                tags_before=[old_tag, pre_tag], tags_after=[new_tag, post_tag],
                backing=[backing_before, backing_after], **retouch)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated #1362 packet header")
    magic, version, ready, failed, tv, count, code, pcm, scan, pcm_errors, *registers = HEADER.unpack_from(raw)
    if version not in GAP_PROGRAMS or (magic, ready, tv, code, pcm, scan) != (
            MAGIC, 1, 1, 0x801D8000, 0x1CC040, 0x1A6800):
        raise ValueError("Unexpected #1362 header or fixture layout")
    vi = dict(zip(VI_NAMES, registers, strict=True))
    if [vi[k] for k in ("control", "origin", "width", "h_start", "v_start", "v_sync", "h_sync", "leap")] != [
            0x13016, scan, 320, 0, 0x002501FF, 525, 3093, 0x0C150C15]:
        raise ValueError("Unexpected #1362 video setup")
    regions = REGION_TUPLES if version >= 5 else BASES
    places = REGION_PLACES if version >= 5 else PLACES
    touches = TOUCH_ROWS if version == 6 else (None,)
    keys = [(*prefix, *plan, *((touch,) if touch else ()))
            for *prefix, touch, plan in product(VISITS, regions, places, FLAGS, FLAGS,
                                                touches, GAP_PROGRAMS[version])]
    layout = RETOUCH_ROW if version == 6 else ROW
    if len(raw) != HEADER.size + layout.size * len(keys):
        raise ValueError(f"Unexpected #1362 packet size {len(raw)}")
    rows = {key: read_row(words, key) for key, words in
            zip(keys, layout.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(sha256=sha256(raw).hexdigest(), version=version, completed=count, failures=failed,
                pcm_errors=pcm_errors, vi=vi, rows=rows)


def compare(terms, *, gap_change=False):
    rows = [row for row, _ in terms]
    phases = {key: intersection([r[key] for r in rows]) for key in
              ("primary_phase", "demand_phase", "pcm_age")}
    lengths = sorted({r["before"]["length"] for r in rows})
    measures = TIMINGS
    if all("retouch_phase" in r for r in rows):
        phases["retouch_phase"] = intersection([r["retouch_phase"] for r in rows])
        measures = (*TIMINGS, "retouch_count", "retouch_to_primary")
    matched = (all(r["valid"] for r in rows) and len(lengths) == 1 and phases["pcm_age"] is not None
               and phases["demand_phase"] is not None and (gap_change or phases["primary_phase"] is not None)
               and ("retouch_phase" not in phases or phases["retouch_phase"] is not None))
    return dict(matched=matched, phases=phases, lengths=lengths,
                all_within_64=all(r["short"] for r in rows),
                signed={k: sum(r[k] * sign for r, sign in terms) for k in measures})


def contrasts(rows):
    for key, row in rows.items():
        visit, region, place, dirty, hot, gap, cadence, *touch = key
        label = key_fields(key)
        if dirty:
            clean = rows[visit, region, place, False, hot, gap, cadence, *touch]
            yield dict(kind="dirty_minus_clean", **label, **compare([(row, 1), (clean, -1)]))
        if not hot:
            warm = rows[visit, region, place, dirty, True, gap, cadence, *touch]
            yield dict(kind="cold_minus_hot", **label, **compare([(row, 1), (warm, -1)]))
            if dirty:
                clean = rows[visit, region, place, False, False, gap, cadence, *touch]
                clean_warm = rows[visit, region, place, False, True, gap, cadence, *touch]
                yield dict(kind="dirty_by_cold", **label,
                           **compare([(row, 1), (clean, -1), (warm, -1), (clean_warm, 1)]))
        control = {"victim_page": "incoming_page", "third_page": "incoming_page",
                   "third_page_other_region": "third_page",
                   "split_predecessor": "same_predecessor_region"}.get(place)
        if control:
            base = rows[visit, region, control, dirty, hot, gap, cadence, *touch]
            yield dict(kind="placement_minus_" + control, **label, **compare([(row, 1), (base, -1)]))
        if gap != GAPS[-1]:
            aged = rows[visit, region, place, dirty, hot, GAPS[-1], 0, *touch]
            yield dict(kind="short_minus_aged", **label, **compare([(row, 1), (aged, -1)], gap_change=True))


def exact_anchors(rows):
    """Cross both cold-demand placements and both predecessors at a realized separation."""
    cadences = sorted({row["cadence"] for row in rows.values()})
    for region, separation, cadence in product(BASES, ANCHORS, cadences):
        cells = {}
        for dirty, placement in product(FLAGS, THIRD_PAGES):
            cells[dirty, placement] = [
                row for row in rows.values()
                if row["valid"] and not row["hot"] and row["dirty"] == dirty
                and row["placement"] == placement and row["region"] == region
                and row["start_separation"] == separation and row["cadence"] == cadence
            ]
        witnesses = {}
        matched_count = 0
        for clean_local, clean_remote, dirty_local, dirty_remote in product(*cells.values()):
            cohort = (clean_local, clean_remote, dirty_local, dirty_remote)
            interaction = compare(list(zip(cohort, (1, -1, -1, 1), strict=True)))
            if not interaction["matched"]:
                continue
            c0, c1, d0, d1 = [row["demand_count"] for row in cohort]
            matched_count += 1
            key = (c0, c1, d0, d1)
            if key in witnesses:
                continue
            witnesses[key] = dict(
                keys=[{k: row[k] for k in KEY_NAMES} for row in cohort],
                primary_phase=interaction["phases"]["primary_phase"],
                demand_phase=interaction["phases"]["demand_phase"],
                pcm_age=interaction["phases"]["pcm_age"],
                ai_length=interaction["lengths"][0],
                final_count=dict(clean_local=c0, clean_remote=c1, dirty_local=d0, dirty_remote=d1),
                dirty_minus_clean_local=d0 - c0, dirty_minus_clean_remote=d1 - c1,
                remote_minus_local_clean=c1 - c0, remote_minus_local_dirty=d1 - d0,
                placement_by_dirty=(d1 - d0) - (c1 - c0))
        yield dict(region=region, start_separation=separation, cadence=cadence,
                   sample_counts=[dict(dirty=dirty, placement=place, count=len(samples))
                                  for (dirty, place), samples in cells.items()],
                   matched_count=matched_count, witnesses=list(witnesses.values()))



def timing_witnesses(cells, plan, *, gap_change):
    witnesses = {}
    selected = [cells[key] for key, _ in plan]
    for cohort in product(*selected):
        contrast = compare([(row, sign) for row, (_, sign) in zip(cohort, plan, strict=True)],
                           gap_change=gap_change)
        if contrast["matched"]:
            key = tuple(contrast["signed"].values())
            witnesses.setdefault(key, dict(contrast,
                keys=[witness_key(row) for row in cohort],
                primary_count=[r["primary_count"] for r in cohort],
                final_count=[r["demand_count"] for r in cohort]))
    return list(witnesses.values())


def match_apertures(rows):
    """Retain exact starts and use realized primary-return ages separately."""
    for field in ("start_separation", "after_primary_return"):
        anchors = ((*ANCHORS, 192) if field == "start_separation"
                   else sorted({row[field] for row in rows}))
        for anchor in anchors:
            current = [row for row in rows if row[field] == anchor]
            for cadence in sorted({row["cadence"] for row in current}):
                yield field, anchor, cadence, [row for row in current if row["cadence"] == cadence]


def region_matches(rows):
    """Compare placements at a common start separation or primary-return age."""
    roles = TOUCH_ROWS if any("touch" in r for r in rows.values()) else (None,)
    for incoming, hot, role in product(REGION_TUPLES, FLAGS, roles):
        eligible = [r for r in rows.values() if r["valid"] and r["region"] == incoming and
                    r["hot"] == hot and r.get("touch") == role]
        for field, anchor, cadence, current in match_apertures(eligible):
            cells = {(dirty, place): [r for r in current if r["dirty"] == dirty and r["placement"] == place]
                     for dirty, place in product(FLAGS, REGION_PLACES)}
            terms = {
                "split_minus_same_clean": (((False, REGION_PLACES[0]), 1), ((False, REGION_PLACES[1]), -1)),
                "split_minus_same_dirty": (((True, REGION_PLACES[0]), 1), ((True, REGION_PLACES[1]), -1)),
                "dirty_minus_clean_split": (((True, REGION_PLACES[0]), 1), ((False, REGION_PLACES[0]), -1)),
                "dirty_minus_clean_same": (((True, REGION_PLACES[1]), 1), ((False, REGION_PLACES[1]), -1)),
                "placement_by_dirty": tuple(zip(cells, (-1, 1, 1, -1), strict=True)),
            }
            for kind, plan in terms.items():
                witnesses = timing_witnesses(cells, plan, gap_change=field == "after_primary_return")
                if witnesses:
                    yield dict(kind=kind, incoming=incoming, field=field, anchor=anchor, cadence=cadence,
                               hot=hot, **({"touch": role} if role else {}), witnesses=witnesses)


def retouch_matches(rows):
    for incoming, dirty, hot in product(REGION_TUPLES, FLAGS, FLAGS):
        eligible = [r for r in rows.values() if r["valid"] and r["region"] == incoming
                    and r["dirty"] == dirty and r["hot"] == hot]
        for field, anchor, cadence, current in match_apertures(eligible):
            cells = {(place, touch): [r for r in current if r["placement"] == place and r["touch"] == touch]
                     for place, touch in product(REGION_PLACES, TOUCH_ROWS)}
            split, same = REGION_PLACES
            for touch in TOUCH_ROWS[1:]:
                plans = {
                    split: (((split, touch), 1), ((split, "old"), -1)),
                    same: (((same, touch), 1), ((same, "old"), -1)),
                    "placement_by_retouch": (((split, touch), 1), ((split, "old"), -1),
                                             ((same, touch), -1), ((same, "old"), 1)),
                }
                for kind, plan in plans.items():
                    witnesses = timing_witnesses(cells, plan, gap_change=field == "after_primary_return")
                    if witnesses:
                        yield dict(kind=kind, incoming=incoming, dirty=dirty, hot=hot, field=field,
                                   anchor=anchor, cadence=cadence, touch=touch, witnesses=witnesses)


def realized_references(rows, reference):
    """Pair equal realized cuts even when their programmed gaps differ."""
    dimensions = ("region", "placement", "dirty", "hot", "touch")
    def group(samples):
        grouped = {}
        for row in samples.values():
            if row["valid"]:
                key = tuple(row[name] for name in dimensions)
                grouped.setdefault(key, []).append(row)
        return grouped

    ours, theirs = group(rows), group(reference)
    for key in sorted(ours.keys() & theirs.keys()):
        for field, anchor, cadence, current in match_apertures(ours[key]):
            other = [r for r in theirs[key] if r["cadence"] == cadence and r[field] == anchor]
            cells = {"measured": current, "reference": other}
            witnesses = timing_witnesses(cells, (("measured", 1), ("reference", -1)),
                                         gap_change=field == "after_primary_return")
            if witnesses:
                yield dict(zip(dimensions, key, strict=True), field=field, anchor=anchor,
                           cadence=cadence, witnesses=witnesses)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    rows = report.pop("rows")
    report["samples"] = list(rows.values())
    report["contrasts"] = list(contrasts(rows))
    if report["version"] >= 5:
        report["region_matches"] = list(region_matches(rows))
        if report["version"] == 6:
            report["retouch_matches"] = list(retouch_matches(rows))
    else:
        report["exact_anchors"] = list(exact_anchors(rows))
    report["references"] = []
    for path in args.reference:
        reference = decode(path.read_bytes())
        other = reference["rows"]
        if reference["failures"] or reference["completed"] != len(other) or not all(r["valid"] for r in other.values()):
            raise ValueError(f"{path}: invalid reference")
        comparison = dict(sha256=reference["sha256"], pairs=[
            dict(key_fields(key), **compare([(row, 1), (other[key], -1)]))
            for key, row in rows.items() if key in other])
        if reference["version"] == report["version"] == 6:
            comparison["realized_matches"] = list(realized_references(rows, other))
        report["references"].append(comparison)
    print(json.dumps(report, indent=2))
    return int(bool(report["failures"] or report["pcm_errors"] or report["completed"] != len(rows)
                    or not all(r["valid"] for r in rows.values())))


if __name__ == "__main__":
    raise SystemExit(main())
