#!/usr/bin/env python3
"""Decode DWT1 short DWS launches and compare independently timed prefixes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_dcache_dense_word import ID, decode_sample, elapsed, intersection

HEADER = Struct(">27I")
ROW = Struct(">44I")
AGES = 21
PREFIXES = (1, 2, 10)
EXPECTED = 2 * 2 * 2 * AGES * len(PREFIXES)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DWT1 header")
    (magic, version, count, expected, flags, stride, parameter, target, victim, origin,
     code, first_pc, *video) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x44575431, 1, ROW.size):
        raise ValueError("Invalid DWT1 header")
    if parameter not in (2, 3) or expected != EXPECTED or count > expected:
        raise ValueError("Invalid DWT1 selection")
    if len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid DWT1 packet length")

    rows = []
    seen = set()
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, mode, dense, age, failed, horizontal, ri_before, ri_after, mi_before, mi_after,
         evicted_first, evicted_last, eviction_errors, data_errors) = words[:14]
        sample = decode_sample(words[14:37])
        padding, clocks, start1, start2, end2, end3, untouched = words[37:]
        if max(visit, mode, dense) > 1 or age >= AGES or padding != 4 * age + visit:
            raise ValueError("Invalid DWT1 arm")
        if sample["lines"] not in PREFIXES and not failed:
            raise ValueError("Invalid DWT1 prefix")
        key = visit, mode, dense, age, sample["lines"]
        if key in seen:
            raise ValueError("Duplicate DWT1 arm")
        seen.add(key)
        open_stamp, close_stamp = sample["count"][:2]
        start_half = elapsed(start1, start2) - 1
        close_half = elapsed(close_stamp, end2) - 1
        valid_phase = (start_half in (0, 1) and close_half in (0, 1)
                       and elapsed(start1, open_stamp) == 4 and elapsed(close_stamp, end3) == 3
                       and clocks == 2 * elapsed(open_stamp, close_stamp) + close_half - start_half)
        lo, hi = sample["opening_age"]
        rows.append(dict(visit=visit, visible=bool(mode), dense=bool(dense), age_index=age,
                         flags=failed, horizontal=horizontal, ri=[ri_before, ri_after],
                         mi=[mi_before, mi_after], eviction=[evicted_first, evicted_last],
                         eviction_errors=eviction_errors, data_errors=data_errors, padding=padding,
                         clocks=clocks, start_triplet=[start1, start2, open_stamp],
                         close_triplet=[close_stamp, end2, end3], valid_phase=valid_phase,
                         halves=[start_half, close_half], first_store_half=1 - start_half,
                         phase=(2 * (open_stamp % 3) + start_half) % 6,
                         opening_clocks=[2 * lo + start_half - 1, 2 * hi + start_half],
                         untouched=untouched, **sample))
    return dict(sha256=sha256(raw).hexdigest(), parameter=parameter, complete=count, expected=expected,
                flags=flags, target=target, victim=victim, origin=origin, code=code,
                store_pc=[first_pc, first_pc + 16], scan_hash=video[-1], vi=video[:-1], rows=rows)


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(r["flags"] or not r["valid_phase"] for r in report["rows"])):
        raise ValueError("Incomplete or failing DWT1 visits")


def comparisons(report):
    table = {(r["visit"], r["age_index"], r["lines"], r["visible"], r["dense"]): r
             for r in report["rows"] if not r["flags"] and r["valid_phase"]}
    for visit in range(2):
        for age in range(AGES):
            for index, end in enumerate(PREFIXES):
                starts = (None, PREFIXES[index - 1]) if index else (None,)
                for start in starts:
                    keys = [(visit, age, lines, visible, dense) for lines in (end, start) if lines is not None
                            for visible in (False, True) for dense in (False, True)]
                    rows = [table.get(k) for k in keys]
                    if any(r is None for r in rows):
                        continue
                    values = [r["clocks"] for r in rows]
                    if start is not None:
                        values = [b - a for a, b in zip(values[4:], values[:4], strict=True)]
                    cs, cd, vs, vd = values
                    yield dict(visit=visit, age_index=age, prefixes=[start, end],
                               age_clocks=[r["opening_clocks"] for r in rows],
                               overlap=intersection(*(r["opening_clocks"] for r in rows)),
                               halves=[r["halves"][0] for r in rows],
                               phases=[r["phase"] for r in rows],
                               clocks=values, visible_minus_closed=[vs - cs, vd - cd],
                               dense_minus_sparse=[cd - cs, vd - vs],
                               interaction=(vd - vs) - (cd - cs))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["comparisons"] = list(comparisons(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
