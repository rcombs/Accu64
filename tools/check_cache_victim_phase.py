#!/usr/bin/env python3
"""Decode the phase-controlled clean and dirty cache victim walk."""

import argparse
from itertools import product
import json
from pathlib import Path

from check_cache_victim_walk import HEADER, PLACEMENTS, VI_NAMES, count_delta, functional as walk_checks, read_trial, span
from check_cache_victim_window import ROW, STORES, VIDEOS, VICTIMS, VISITS, beam_offset

AUDIO = ("empty", "active")
MISSES = (1, 2)
AGES = (1008, 1344, 1760)
CUTS = ("first_demand", "second_demand", "second_return")
WINDOWS = ("early", "late")
APERTURES = ("full", *(f"{window}_{cut}" for window, cut in product(WINDOWS, CUTS)))
AXES = (VISITS, VIDEOS, AUDIO, MISSES, VICTIMS, STORES, AGES, APERTURES)
KEYS = ("visit", "video", "audio", "misses", "victim", "store", "age", "aperture")
ROWS = tuple(product(*AXES))


def relative(event, prior):
    return [count_delta(event[0], prior[1]), count_delta(event[1], prior[0])]


def decode(raw):
    if len(raw) != HEADER.size + len(ROWS) * ROW.size:
        raise ValueError(f"Unexpected phase packet length {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x43565733, 1, 1) or h[6] != 512:
        raise ValueError("Invalid cache victim phase header")
    rows = {}
    for key, words in zip(ROWS, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        visit, video, audio, misses, victim, store, age, aperture = key
        parent = (visit, video, audio, misses, victim, store, "alternating")
        row = read_trial(words[:32] + words[34:], parent)
        start, end = words[32:34]
        row.update(age=age, aperture=aperture, window=[start, end],
                   ai_sample_age=relative(row["before"]["count"], row["submit"]),
                   ai_start_age=relative([row["start"]] * 2, row["submit"]))
        if aperture != "full":
            row.update(window_count=count_delta(end, start),
                       opening_minus_beam=beam_offset(start, row["anchor"]),
                       cut_minus_beam=beam_offset(end, row["anchor"]),
                       prelude=count_delta(start, row["start"]))
        rows[key] = row
    return dict(failed=h[3], tv=h[4], completed=h[5], steps=h[6], code=h[7], arena=h[8], pcm=h[9],
                scan=h[10], pcm_errors=h[11], vi=dict(zip(VI_NAMES, h[12:26], strict=True)),
                before=list(h[26:30]), after=list(h[30:34]), rows=rows)


def functional(data):
    if (data["code"], data["arena"], data["pcm"], data["scan"]) not in PLACEMENTS:
        return ["Unexpected preloaded fixture placement"]
    if data["failed"] or data["completed"] != len(ROWS):
        failures = [(key, row["failed"], row["start_minus_beam"]) for key, row in data["rows"].items()
                    if row["failed"]]
        return [f"Setup {data['failed']:#x}, {data['completed']}/{len(ROWS)} complete, {failures[:8]}"]
    problems = []
    for age, aperture in product(AGES, APERTURES):
        rows = {key[:6] + ("alternating",): row for key, row in data["rows"].items()
                if key[6:] == (age, aperture)}
        problems += walk_checks(dict(data, rows=rows, completed=len(rows)), expected_rows=len(rows))
    for key, row in data["rows"].items():
        age, aperture = key[-2:]
        if not 0 <= row["start_minus_beam"][0] - age <= 8:
            problems.append(f"{key}: missed opening deadline")
        if aperture == "full":
            if any(row["window"]):
                problems.append(f"{key}: unexpected internal Count")
        else:
            _, closing = row["window"]
            if not (0 < row["prelude"] < row["count"] and row["window_count"] > 0
                    and count_delta(row["end"], closing) > 0):
                problems.append(f"{key}: internal Count outside the walk")
            if (row["prelude"] > row["count"] // 2) != aperture.startswith("late_"):
                problems.append(f"{key}: internal Count in the wrong half")
    return problems


def common(intervals):
    low = max(lo for lo, _ in intervals)
    high = min(hi for _, hi in intervals)
    return [low, high] if low <= high else None


def align(rows):
    beam = common([row["start_minus_beam"] for row in rows])
    result = dict(beam_opening=beam, matched=beam is not None)
    if rows[0]["audio"] == "active":
        lengths = sorted({row["before"]["length"] for row in rows})
        sample_age = common([row["ai_sample_age"] for row in rows])
        start_age = common([row["ai_start_age"] for row in rows])
        result.update(ai_lengths=lengths, ai_sample_age=sample_age, ai_start_age=start_age,
                      matched=beam is not None and len(lengths) == 1
                      and sample_age is not None and start_age is not None)
    return result


def contrasts(data):
    rows = data["rows"]
    for visit, video, audio, store, age in product(VISITS, VIDEOS, AUDIO, STORES, AGES):
        def sample(misses, victim, aperture):
            return rows[visit, video, audio, misses, victim, store, age, aperture]

        def contrast(aperture, counts, opening, pairs):
            clean_one, dirty_one, clean_two, dirty_two = counts
            one = dirty_one - clean_one
            two = dirty_two - clean_two
            return dict(visit=visit, video=video, audio=audio, store=store, age=age, aperture=aperture,
                        counts=counts, opening=opening, paired_opening=pairs,
                        clean_two_minus_one=clean_two - clean_one, dirty_minus_clean=[one, two],
                        dirty_cost_two_minus_one=two - one)

        for aperture in APERTURES:
            picked = [sample(misses, victim, aperture) for misses, victim in product(MISSES, VICTIMS)]
            field = "count" if aperture == "full" else "window_count"
            opening = align(picked)
            pairs = [align(picked[i:i + 2]) for i in (0, 2)]
            yield contrast(aperture, [row[field] for row in picked], opening, pairs)
            if aperture.endswith("_first_demand"):
                window = aperture.split("_", 1)[0]
                yield contrast(f"{window}_prelude", [row["prelude"] for row in picked], opening, pairs)
        for window, first in product(WINDOWS, (0, 1)):
            # These service estimates subtract separate observations of adjacent cuts.
            cuts = (f"{window}_{CUTS[first]}", f"{window}_{CUTS[first + 1]}")
            picked = [sample(misses, victim, cut) for misses, victim, cut in product(MISSES, VICTIMS, cuts)]
            services = [picked[i + 1]["window_count"] - picked[i]["window_count"] for i in range(0, 8, 2)]
            yield contrast(f"{window}_walker_{first + 1}_service", services, align(picked),
                           [align(picked[i:i + 4]) for i in (0, 4)])


def absolute(data):
    rows = data["rows"]
    for key in product(*AXES[1:]):
        visits = [rows[(visit, *key)] for visit in VISITS]
        counts = dict(full=span(r["count"] for r in visits))
        if key[-1] != "full":
            counts.update(window=span(r["window_count"] for r in visits),
                          prelude=span(r["prelude"] for r in visits))
        yield dict(zip(KEYS[1:], key, strict=True), **counts)


def against(data, reference):
    for key, row in data["rows"].items():
        control = reference["rows"][key]
        fields = ("count",) if key[-1] == "full" else ("count", "prelude", "window_count")
        yield dict(zip(KEYS, key, strict=True), opening=align([row, control]),
                   signed={field: row[field] - control[field] for field in fields})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--against", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        problems = functional(data)
        if problems:
            raise ValueError("\n".join(problems[:12]))
        report = dict(data, rows=list(data["rows"].values()), absolute=list(absolute(data)),
                      contrasts=list(contrasts(data)), against={})
        for path in args.against:
            reference = decode(path.read_bytes())
            if functional(reference):
                raise ValueError(f"{path}: incomplete reference")
            report["against"][str(path)] = list(against(data, reference))
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{data['completed']} verified arms, "
              f"{sum(row['opening']['matched'] for row in report['contrasts'])}"
              f"/{len(report['contrasts'])} phase-matched contrasts")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
