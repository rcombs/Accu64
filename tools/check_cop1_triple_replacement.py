#!/usr/bin/env python3
"""Decode the #797:10 DTR1 packet and its within-phase contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_cop1_triple_issue import CLOCK, elapsed

HEADER = struct.Struct(">20I")
ROW = struct.Struct(">62I")
TREATMENTS = ("resident", "first_clean", "last_clean", "all_clean", "first_dirty", "all_dirty")
GAPS = (0, 1, 4)
CASES = len(TREATMENTS) * len(GAPS)
ROWS = 6 * CASES


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DTR1 header")
    (magic, version, complete, flags, stride, cases, demand, alias, scan, spill, live,
     code, loop, middle, last, consumer, records, record_stride, beam, scan_hash) = HEADER.unpack_from(raw)
    if (magic, version, stride, cases) != (0x44545231, 1, ROW.size, CASES):
        raise ValueError("Invalid DTR1 header")
    if complete > ROWS or len(raw) != HEADER.size + complete * stride or (complete != ROWS and not flags):
        raise ValueError("Invalid DTR1 packet length")
    visits = []
    keys = set()
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, visible, descending, profile, gap, alias_mask, invalid, dirty, failed,
         ri_before, ri_after, mi_before, mi_after, backing_hash, demand_hash, data_errors, tag_errors,
         *data) = row
        c = data[:20]
        origin, phase, lead, ri_lo, ri_hi, ri_active, ri_ordered, prime, a, b, e, f, cycles = data[32:]
        if (visit > 1 or visible or descending or profile >= CASES or gap != GAPS[profile % len(GAPS)]
                or (not failed and (phase not in (0, 2, 4) or lead != (512 if visit else 256)))):
            raise ValueError("Invalid DTR1 visit metadata")
        key = visit, phase, profile
        if key in keys and not failed:
            raise ValueError("Duplicate DTR1 visit")
        keys.add(key)
        visits.append(dict(
            visit=visit, profile=profile, treatment=TREATMENTS[profile // len(GAPS)], gap=gap,
            alias_mask=alias_mask, invalid_mask=invalid, dirty_mask=dirty, flags=failed,
            ri=[ri_before, ri_active, ri_ordered, ri_after], mi=[mi_before, mi_after],
            backing_hash=backing_hash, demand_hash=demand_hash, data_errors=data_errors, tag_errors=tag_errors,
            beam_edge=dict(previous=c[0], beam=c[1], count=c[2:4]), after=c[10:13],
            count=[a, b, c[7], c[8], e, f], ordered=c[9],
            cycles=cycles, issue=elapsed(c[7], c[8]), drain=elapsed(c[8], c[9]),
            origin=origin, phase=phase, lead=lead, ri_edge=[ri_lo, ri_hi],
            ri_age=[elapsed(ri_hi, c[7]), elapsed(ri_lo, c[7])], prime=prime,
            checksums=dict(zip(CLOCK, c[13:19], strict=True)),
            tag_before=data[20:26], tag_after=data[26:32]))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags,
                physical=dict(demand=demand, alias=alias, scan=scan),
                cached=dict(spill=spill, live=live, code=code, loop=loop,
                            middle=middle, last_adjacent=last, mfc1=consumer),
                records=records, record_stride=record_stride, beam=beam, scan_hash=scan_hash, visits=visits)


def contrasts(report):
    index = {(r["visit"], r["phase"], r["treatment"], r["gap"]): r
             for r in report["visits"] if not r["flags"]}
    for (visit, phase, treatment, gap), row in index.items():
        if treatment in ("first_dirty", "all_dirty"):
            control = treatment.replace("dirty", "clean") if treatment == "all_dirty" else "all_clean"
        else:
            control = "resident"
        comparisons = []
        if treatment != control:
            comparisons.append((control, gap))
        if gap:
            comparisons.append((treatment, 0))
        for reference, reference_gap in comparisons:
            other = index.get((visit, phase, reference, reference_gap))
            if other is None:
                continue
            lo = max(row["ri_age"][0], other["ri_age"][0])
            hi = min(row["ri_age"][1], other["ri_age"][1])
            yield dict(visit=visit, phase=phase, treatment=treatment, gap=gap,
                       reference=reference, reference_gap=reference_gap,
                       shared_ri_age=[lo, hi] if lo <= hi else None,
                       **{k: row[k] - other[k] for k in ("cycles", "issue", "drain")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
