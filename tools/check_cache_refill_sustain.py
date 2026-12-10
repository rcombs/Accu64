#!/usr/bin/env python3
"""Decode the sustained #1362 profile and compare matched refill apertures."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_admission import intersection, relative
    from .check_cache_victim_short import BASES, HEADER, MAGIC
    from .check_cache_victim_walk import VI_NAMES, count_delta, edge, sound
else:
    from check_cache_victim_admission import intersection, relative
    from check_cache_victim_short import BASES, HEADER, MAGIC
    from check_cache_victim_walk import VI_NAMES, count_delta, edge, sound

HISTORIES = ("hot", "clean", "dirty")
GAPS = (37, 192)
PHASES = range(5)
AGED_PHASE = 4
VERSION = 7
SPACING_VERSION = 8
ROW = struct.Struct(">65I")
SPACING_ROW = struct.Struct(">68I")
ARMS = tuple(product(BASES, HISTORIES, (False, True), GAPS, PHASES))
ITERATIONS = (1, 17)
SPACING_ARMS = tuple(product(BASES, ITERATIONS, (False, True), GAPS, PHASES))
TIMINGS = ("first", "last", "prefix", "primary", "demand", "ordered", "through_order")


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete sustained refill packet header")
    magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors, *vi = HEADER.unpack_from(raw)
    if (magic, ready) != (MAGIC, 1) or version not in (VERSION, SPACING_VERSION):
        raise ValueError("Unexpected sustained refill packet header")
    spacing = version == SPACING_VERSION
    arms, row = (SPACING_ARMS, SPACING_ROW) if spacing else (ARMS, ROW)
    if completed > 2 * len(arms) or len(raw) != HEADER.size + 2 * len(arms) * row.size:
        raise ValueError("Unexpected sustained refill packet size")
    rows = []
    for index, words in enumerate(row.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(index, len(arms))
        region, mode_key, dirty, gap, phase = arms[arm]
        history = "dirty" if spacing else mode_key
        launch, anchor = edge(words[1:5]), edge(words[5:9])
        submit = list(words[9:11])
        before, after = sound(words[11:18]), sound(words[18:25])
        timed = dict(zip(
            "old incoming demand trigger deadline dirty hot prime_end issued primary_return demand_start "
            "demand_return incoming_data demand_data primary_before demand_before primary_after demand_after "
            "backing_before backing_after".split(), words[25:45], strict=True))
        mode, lead, nominal, target, first, first_done, last, last_done, checksum, ordered, ordered_done = words[54:65]
        if index < completed and (mode, nominal, timed["dirty"]) != (HISTORIES.index(history), gap, dirty):
            raise ValueError(f"Unexpected arm key at {index}")
        issued = timed["issued"]
        durations = dict(first=count_delta(first_done, first), last=count_delta(last_done, last),
                         prefix=count_delta(last_done, first), primary=count_delta(timed["primary_return"], timed["issued"]),
                         demand=count_delta(timed["demand_return"], timed["demand_start"]),
                         ordered=count_delta(ordered_done, ordered), through_order=count_delta(ordered_done, timed["issued"]))
        rows.append(dict(visit=visit, arm=arm, region=region, history=history, dirty=dirty, gap=gap, phase=phase,
                         failed=words[0], launch=launch, anchor=anchor, submit=submit, before=before, after=after,
                         devices_before=list(words[45:49]), devices_after=list(words[49:53]), word_errors=words[53],
                         timed=timed, lead=lead, prefix_target=target, first=[first, first_done],
                         last=[last, last_done], ordered=[ordered, ordered_done], checksum=checksum,
                         durations=durations, primary_phase=relative(issued, anchor["count"]),
                         pcm_age=relative(issued, submit), prefix_age=count_delta(timed["issued"], last_done),
                         demand_age=count_delta(timed["demand_start"], timed["primary_return"]),
                         ordered_age=count_delta(ordered, timed["primary_return"])))
        if spacing:
            iterations, penultimate, penultimate_done = words[65:]
            if index < completed and iterations != mode_key:
                raise ValueError(f"Unexpected pause at arm {index}")
            durations.update(penultimate=count_delta(penultimate_done, penultimate),
                             final_return_to_issue=count_delta(last, penultimate_done),
                             final_issue_to_issue=count_delta(last, penultimate))
            rows[-1].update(iterations=iterations, penultimate=[penultimate, penultimate_done],
                            first_phase=relative(first, anchor["count"]),
                            penultimate_phase=relative(penultimate, anchor["count"]),
                            last_phase=relative(last, anchor["count"]),
                            demand_phase=relative(timed["demand_start"], anchor["count"]),
                            first_pcm_age=relative(first, submit),
                            slips=dict(first=count_delta(first, target),
                                       primary=count_delta(issued, timed["trigger"]),
                                       demand=count_delta(timed["demand_start"], timed["deadline"])))
    return dict(version=version, sha256=sha256(raw).hexdigest(), failed=failed, completed=completed, tv=tv,
                code=code, pcm=pcm, scan=scan, pcm_errors=pcm_errors, vi=dict(zip(VI_NAMES, vi, strict=True)), rows=rows)


def matches(*rows):
    if any(r["failed"] & 15 or not r["timed"]["issued"] for r in rows):
        return None
    if len({r["before"]["length"] for r in rows}) != 1 or len({r["phase"] == AGED_PHASE for r in rows}) != 1:
        return None
    beam = intersection([r["primary_phase"] for r in rows])
    audio = intersection([r["pcm_age"] for r in rows])
    if beam is None or audio is None:
        return None
    ages = [r["prefix_age"] for r in rows]
    return dict(primary_phase=beam, pcm_age=audio, ai_len=rows[0]["before"]["length"],
                prefix_ages=ages, prefix_age_spread=max(ages) - min(ages),
                demand_ages=[r["demand_age"] for r in rows], ordered_ages=[r["ordered_age"] for r in rows])


def analysis(capture, refs):
    if any(ref["version"] != capture["version"] for ref in refs):
        raise ValueError("References must use the same sustained refill packet version")
    if capture["version"] == SPACING_VERSION:
        return spacing_analysis(capture, refs)
    rows = capture["rows"]
    pairs, primary_pairs, interactions, references = [], [], [], {}
    lookup = {(r["visit"], r["region"], r["history"], r["dirty"], r["gap"], r["phase"]): r for r in rows}
    def group(visit, region, history, dirty, gap):
        return [lookup[visit, region, history, dirty, gap, phase] for phase in PHASES]
    for visit, region, gap in product(range(2), BASES, GAPS):
        for history in HISTORIES:
            for x, y in product(group(visit, region, history, True, gap),
                                group(visit, region, history, False, gap)):
                aperture = matches(x, y)
                if aperture is not None:
                    primary_pairs.append(dict(visit=visit, region=region, gap=gap, history=history,
                                              arms=[x["arm"], y["arm"]], aperture=aperture,
                                              signed={k: x["durations"][k] - y["durations"][k] for k in TIMINGS}))
        for a, b in (("dirty", "clean"), ("clean", "hot"), ("dirty", "hot")):
            for dirty in (False, True):
                for x, y in product(group(visit, region, a, dirty, gap), group(visit, region, b, dirty, gap)):
                    aperture = matches(x, y)
                    if aperture is None:
                        continue
                    pairs.append(dict(visit=visit, region=region, gap=gap, primary_dirty=dirty, contrast=f"{a}-{b}",
                                      arms=[x["arm"], y["arm"]], aperture=aperture,
                                      signed={k: x["durations"][k] - y["durations"][k] for k in TIMINGS}))
        for x, y, z, w in product(*(group(visit, region, history, dirty, gap)
                                   for history, dirty in (("dirty", True), ("dirty", False),
                                                          ("clean", True), ("clean", False)))):
            aperture = matches(x, y, z, w)
            if aperture is None:
                continue
            interactions.append(dict(visit=visit, region=region, gap=gap, aperture=aperture,
                                     arms=[t["arm"] for t in (x,y,z,w)],
                                     signed={k:x["durations"][k]-y["durations"][k]-z["durations"][k]+w["durations"][k]
                                             for k in TIMINGS}))
    def match_key(r):
        return r["visit"], r["region"], r["history"], r["dirty"], r["gap"]
    for ref in refs:
        comparisons = []
        for r in rows:
            for other in ref["rows"]:
                if match_key(r) != match_key(other):
                    continue
                aperture = matches(r, other)
                if aperture is not None:
                    comparisons.append(dict(visit=r["visit"], arms=[r["arm"], other["arm"]],
                                            history=r["history"], primary_dirty=r["dirty"], gap=r["gap"],
                                            aperture=aperture,
                                            signed={k: r["durations"][k] - other["durations"][k] for k in TIMINGS}))
        references[ref["sha256"]] = comparisons
    return dict(history_pairs=pairs, primary_dirty_pairs=primary_pairs,
                dirty_interactions=interactions, references=references)


def spacing_analysis(capture, refs):
    def compare(a, b):
        fields = ("first_phase", "penultimate_phase", "last_phase", "primary_phase", "demand_phase",
                  "pcm_age", "first_pcm_age")
        apertures = {field: intersection([a[field], b[field]]) for field in fields}
        return dict(visit=a["visit"], region=a["region"], primary_dirty=a["dirty"], gap=a["gap"],
                    iterations=a["iterations"], arms=[a["arm"], b["arm"]],
                    phases=[a["phase"], b["phase"]], apertures=apertures,
                    device_match=not ((a["failed"] | b["failed"]) & 15) and
                    a["before"]["length"] == b["before"]["length"],
                    prefix_ages=[a["prefix_age"], b["prefix_age"]],
                    demand_ages=[a["demand_age"], b["demand_age"]], slips=[a["slips"], b["slips"]],
                    signed={key: value - b["durations"][key] for key, value in a["durations"].items()})

    def cohort(row):
        return row["visit"], row["region"], row["dirty"], row["gap"]

    rows = capture["rows"]
    lookup = {(cohort(row), row["phase"]): row for row in rows if row["iterations"] == ITERATIONS[0]}
    pairs = [compare(lookup[(cohort(row), row["phase"])], row) for row in rows
             if row["iterations"] == ITERATIONS[1] and (cohort(row), row["phase"]) in lookup]
    references = {}
    for ref in refs:
        groups = {}
        for other in ref["rows"]:
            key = (cohort(other), other["iterations"], other["phase"] == AGED_PHASE)
            groups.setdefault(key, []).append(other)
        references[ref["sha256"]] = [
            compare(row, other)
            for row in rows
            for other in groups.get((cohort(row), row["iterations"], row["phase"] == AGED_PHASE), [])
        ]
    return dict(short_minus_spaced=pairs, references=references)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report.update(analysis(report, [decode(path.read_bytes()) for path in args.reference]))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2)+"\n")
    arms = SPACING_ARMS if report["version"] == SPACING_VERSION else ARMS
    print(f"{report['completed']}/{2*len(arms)} arms, ROM failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != 2 * len(arms))


if __name__ == "__main__":
    raise SystemExit(main())
