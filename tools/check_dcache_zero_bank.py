#!/usr/bin/env python3
"""Decode raw #1509 timing diagnostics."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_dcache_zero_scale import DEVICES, elapsed, intersection
else:
    from check_dcache_zero_scale import DEVICES, elapsed, intersection

HEADER = struct.Struct(">25I")
ROW = struct.Struct(">88I")
PHASES = (192, 232, 1632)
WORKLOADS = ("single", "ring", "sham")
ORIGINS = ("same_region", "other_region")
WINDOWS = ("empty", "passing")
KEYS = tuple(product(range(2), PHASES, WORKLOADS, ORIGINS, WINDOWS))
AXES = ("prime_opening", "opening", "dwell")
VIDEO = "control origin width v_sync h_sync leap h_start v_start x_scale y_scale refresh beam".split()


def cuts(words, single):
    nominal, edge_lo, edge_hi, prev, now, start, eight, end, beam, beam_count, *witnesses, first = words
    opening = [elapsed(start, edge_hi), elapsed(start, edge_lo)]
    durations = {"first": elapsed(first, start)}
    if not single:
        durations.update(eight=elapsed(eight, start), full=elapsed(end, start),
                         second_through_eighth=elapsed(eight, first), ninth_through_last=elapsed(end, eight))
    return dict(delay=nominal, edge=[edge_lo, edge_hi], opening=opening, start=start, first=first,
                eight=None if single else eight, end=end, beam=[prev, now, beam],
                end_beam_count=beam_count, witnesses=witnesses, counts=durations)


def decode(raw):
    if raw[:4] != b"ZBV1" or len(raw) != HEADER.size + len(KEYS) * ROW.size:
        raise ValueError(f"invalid #1509 bank packet magic or size ({len(raw)} bytes)")
    _, version, ready, failed, complete, target, prime, alias, near, far, line, *video = HEADER.unpack_from(raw)
    if (version, ready) != (1, 1):
        raise ValueError(f"invalid #1509 packet version or ready flag ({version}, {ready})")

    rows = {}
    for key, w in zip(KEYS, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        visit, delay, workload, origin, window = key
        sequence, failures = w[:2]
        if not sequence:
            continue
        before, after = [dict(zip(VIDEO, w[j:j + len(VIDEO)], strict=True)) for j in (38, 50)]
        pre, post = [dict(zip(DEVICES, w[j:j + len(DEVICES)], strict=True)) for j in (62, 75)]
        row = dict(visit=visit, delay=delay, workload=workload, origin=origin, window=window,
                   sequence=sequence, failures=failures, target_errors=w[6], guard_errors=w[7],
                   video=[before, after], devices=[pre, post])
        if failures:
            row.update(prime_raw=w[8:23], demand_raw=w[23:38])
        else:
            p = cuts(w[8:23], True)
            d = cuts(w[23:38], workload == "single")
            dwell = [elapsed(d["start"], p["end"]), elapsed(d["start"], p["start"])]
            row.update(prime=p, demand=d, prime_opening=p["opening"], opening=d["opening"], dwell=dwell)
        rows[key] = row
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, target=target, prime=prime, alias=alias,
                complete=complete, halfline=line, origins=dict(zip(ORIGINS, (near, far), strict=True)),
                vi=video, rows=rows)


def deltas(rows, signs):
    return {metric: sum(sign * row["demand"]["counts"][metric] for row, sign in zip(rows, signs, strict=True))
            for metric in rows[0]["demand"]["counts"]}


def contrasts(rows):
    for visit, delay, workload in product(range(2), PHASES, WORKLOADS):
        group = tuple(rows.get((visit, delay, workload, origin, window)) for origin, window in product(ORIGINS, WINDOWS))
        if any(row is None or row["failures"] for row in group):
            continue
        apertures = {axis: intersection([r[axis] for r in group]) for axis in AXES}
        se, sp, oe, op = group
        yield dict(visit=visit, delay=delay, workload=workload, aperture=apertures,
                   matched=all(v is not None for v in apertures.values()),
                   signed=dict(origin_passing=deltas((sp, op), (1, -1)),
                               origin_empty=deltas((se, oe), (1, -1)),
                               vertical_same=deltas((sp, se), (1, -1)),
                               vertical_other=deltas((op, oe), (1, -1)),
                               origin_by_vertical=deltas(group, (-1, 1, 1, -1))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    results = []
    try:
        for path in args.packets:
            report = decode(path.read_bytes())
            report.update(file=str(path), contrasts=list(contrasts(report["rows"])), rows=list(report["rows"].values()))
            results.append(report)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
