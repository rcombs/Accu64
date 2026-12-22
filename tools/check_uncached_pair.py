#!/usr/bin/env python3
"""Decode UCP1 measurements and compare matched uncached-read schedules."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

ID = 2520
HEADER = Struct(">22I")
ROW = Struct(">30I")
STATES = ("invalid", "hit", "dirty_victim")
PRIMES = ("first_only", "same_page", "other_page")
U32 = 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated UCP1 header")
    (magic, version, argument, count, expected, stride, flags, first, second, prefix,
     count_pc, loop, load, stop, target, same, other, victim, origin, ticks,
     start_ri, end_ri) = HEADER.unpack_from(raw)
    if magic != 0x55435031 or version not in (1, 2, 3) or stride != ROW.size:
        raise ValueError("Invalid UCP1 header")
    gaps = tuple(range(3, 10)) if argument else (3, 4, 5)
    if argument not in (0, 1, 2) or expected != 4 * (2 + len(gaps) * 9):
        raise ValueError("Invalid UCP1 selection")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid UCP1 packet size")

    rows = []
    keys = set()
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, wanted, gap, state, prime, original, failed, core, setup, opening, launch,
         donor, second_address, before_tag, *tail) = words
        if (visit not in (0, 1) or wanted not in (0, 3) or gap not in gaps or state >= len(STATES)
                or prime >= len(PRIMES) or original not in (0, 1)
                or (original and (gap != 3 or state == 2 or prime != 2))):
            raise ValueError("Invalid UCP1 visit metadata")
        key = visit, wanted, gap, state, prime, original
        if key in keys:
            raise ValueError("Duplicate UCP1 visit")
        keys.add(key)
        opened, stamps, values = tail[:3], tail[3:9], tail[9:11]
        after_tag, checksum, accumulator, word, done = tail[11:]
        open_half = ((opened[1] - opened[0]) & U32) - 1
        prefix_half = ((stamps[1] - stamps[0]) & U32) - 1
        close_half = ((stamps[4] - stamps[3]) & U32) - 1
        span = (2 * ((stamps[0] - opened[2]) & U32) + prefix_half - open_half
                if not original and done else None)
        prime_clocks = span - 3 - gap - (prime == 0) if span is not None else None
        rows.append(dict(visit=visit, wanted=wanted, gap=gap, state=STATES[state],
                         prime=PRIMES[prime], original=bool(original), flags=failed, core=core,
                         prime_clocks=prime_clocks, guest_prime_clocks=setup,
                         opening_to_prefix=span,
                         opening_to_close=2 * ((stamps[3] - opened[2]) & U32) + close_half - open_half
                         if not original and done else None,
                         pre_prime_phase=opening if not original else None, launch_phase=launch,
                         stamp_halves=[open_half if not original else None, prefix_half, prefix_half, close_half],
                         open=opened, stamps=stamps, second_address=second_address,
                         tags=[before_tag, after_tag], values=values, donor=donor,
                         checksum=checksum, accumulator=accumulator, word=word, done=done))
    return dict(sha256=sha256(raw).hexdigest(), version=version, argument=argument, complete=count, expected=expected,
                flags=flags, origin=origin, ticks=ticks, ri=[start_ri, end_ri],
                pcs=dict(first=first, second=second, prefix=prefix, count=count_pc, loop=loop,
                         load=load, stop=stop),
                data=dict(target=target, same=same, other=other, victim=victim), rows=rows)


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(r["flags"] or r["done"] != 1 for r in report["rows"])):
        raise ValueError("Incomplete or failing UCP1 visits")
    if report["version"] >= 2 and any(not r["original"] and r["prime_clocks"] != r["guest_prime_clocks"]
                                      for r in report["rows"]):
        raise ValueError("UCP1 guest and raw setup clocks differ")


def contrasts(report):
    cohorts = {}
    for r in report["rows"]:
        if r["original"] or r["flags"] or not r["done"]:
            continue
        cohort = cohorts.setdefault((r["visit"], r["wanted"], r["gap"]), {})
        cohort[r["state"], r["prime"]] = r
    for (visit, wanted, gap), arms in sorted(cohorts.items()):
        if len(arms) != len(STATES) * len(PRIMES):
            continue
        for first, second in (("first_only", "same_page"), ("first_only", "other_page"),
                              ("same_page", "other_page")):
            effects = {}
            for state in STATES:
                a, b = arms[state, first], arms[state, second]
                effects[state] = dict(prime=b["prime_clocks"] - a["prime_clocks"],
                                      core=b["core"] - a["core"],
                                      launch_shift=b["opening_to_prefix"] - a["opening_to_prefix"],
                                      phases=[a["launch_phase"], b["launch_phase"]])
            yield dict(visit=visit, wanted=wanted, gap=gap, first=first, second=second,
                       states=effects, cold_minus_hot=effects["invalid"]["core"] - effects["hit"]["core"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["contrasts"] = list(contrasts(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
