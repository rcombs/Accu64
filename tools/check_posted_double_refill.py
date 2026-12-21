#!/usr/bin/env python3
"""Decode PDF1 and compare the posted/demand and dirty/redirect interactions."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

ID = 2519
HEADER = Struct(">29I")
ROW = Struct(">37I")
PAIR = ("warm", "cold", "warm_follower")
U32 = 0xffffffff


def elapsed(start, end):
    return (end - start) & U32


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PDF1 header")
    (magic, version, argument, count, expected, stride, flags, runner, slots, first, follower,
     destination, stamp, demand, victim, sink, prime_post, prime_first, prime_final, initial_ri,
     final_ri, control, hstart, vstart, hsync, vsync, leap, origin, ticks) = HEADER.unpack_from(raw)
    if magic != 0x50444631 or version not in (1, 2) or stride != ROW.size:
        raise ValueError("Invalid PDF1 header")
    phases = range(6) if argument and version == 2 else (0, 3)
    leads = (384, 1024) if argument else (384,)
    if argument not in (0, 1, 2) or expected != 2 * len(leads) * len(phases) * 24:
        raise ValueError("Invalid PDF1 selection")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid PDF1 packet size")
    rows = []
    keys = set()
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, lead, phase, pair, cold, dirty, posted, failed, cycles, ri_before, start,
         *fields) = words
        if (visit > 1 or lead not in leads or phase not in phases
                or pair >= len(PAIR) or max(cold, dirty, posted) > 1):
            raise ValueError("Invalid PDF1 visit metadata")
        key = visit, lead, phase, pair, cold, dirty, posted
        if key in keys:
            raise ValueError("Duplicate PDF1 visit")
        keys.add(key)
        counts = fields[:6]
        slot, edge_lo, edge_hi, gate, ri_close = fields[6:11]
        pre, post, primers = fields[11:15], fields[15:19], fields[19:22]
        marker, old_demand, old_victim, done = fields[22:]
        half = elapsed(*counts[:2]) - 1
        slot_count = elapsed(counts[2], slot)
        rows.append(dict(visit=visit, lead=lead, phase=phase, pair=PAIR[pair], final_cold=bool(cold),
                         dirty=bool(dirty), posted=2 * posted, flags=failed, cycles=cycles,
                         origin=start, counts=counts, slot=slot, slot_count=slot_count,
                         slot_cpu=[2 * slot_count - half, 2 * slot_count + 1 - half],
                         destination_after_slot=elapsed(slot, counts[3]),
                         half=half, raw_phase=(2 * (counts[2] % 3) + half) % 6,
                         edge=[edge_lo, edge_hi], gate=gate,
                         opening=[elapsed(edge_hi, counts[2]), elapsed(edge_lo, counts[2])],
                         ri=[ri_before, ri_close], tags=[pre, post], primes=primers,
                         marker=marker, backing=[old_demand, old_victim], done=done))
    return dict(sha256=sha256(raw).hexdigest(), version=version, argument=argument, complete=count, expected=expected,
                flags=flags, origin=origin, ticks=ticks, ri=[initial_ri, final_ri],
                pcs=dict(runner=runner, slots=slots, first=first, follower=follower,
                         destination=destination, stamp=stamp),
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
    cohorts = {}
    for r in report["rows"]:
        if r["flags"]:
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
