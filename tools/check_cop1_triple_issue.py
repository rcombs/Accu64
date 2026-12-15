#!/usr/bin/env python3
"""Decode DTI1 issue, replacement and dirty-victim contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">21I")
ROW = struct.Struct(">49I")
ARMS = 23
ROWS = 2 * 2 * 2 * ARMS
TREATMENTS = (
    "resident", "clean_alias", "invalid", "first_miss", "last_miss",
    "dirty_first", "dirty_middle", "dirty_last", "dirty_all",
)
PROFILES = (tuple((case, gap) for case in TREATMENTS[:3] for gap in (0, 1, 2, 4, 7)) +
            (("first_miss", 0), ("first_miss", 1), ("last_miss", 0), ("last_miss", 4)) +
            tuple((case, 0) for case in TREATMENTS[5:]))
CLOCK = ("links", "middle", "last", "spill", "next", "fcsr")


def elapsed(start, end):
    return (end - start) & MASK


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DTI1 header")
    (magic, version, complete, flags, stride, cases, demand, alias, scan, spill, live,
     code, loop, middle, last, consumer, records, record_stride, line, launch, scan_hash) = HEADER.unpack_from(raw)
    if (magic, version, stride, cases) != (0x44544931, 1, ROW.size, ARMS):
        raise ValueError("Invalid DTI1 header")
    if complete > ROWS or len(raw) != HEADER.size + complete * stride or (complete != ROWS and not flags):
        raise ValueError("Invalid DTI1 packet length")
    visits = []
    keys = set()
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, visible, descending, profile, gaps, alias_mask, invalid_mask, dirty_mask, failed,
         ri_before, ri_after, mi_before, mi_after, backing_hash, demand_hash, data_errors, tag_errors,
         *values) = row
        if visit > 1 or visible > 1 or descending > 1 or profile >= ARMS or gaps != PROFILES[profile][1]:
            raise ValueError("Invalid DTI1 visit metadata")
        key = visit, visible, descending, profile
        if key in keys:
            raise ValueError("Duplicate DTI1 visit")
        keys.add(key)
        c = values[:20]
        lo, hi = elapsed(c[3], c[7]), elapsed(c[2], c[7])
        visits.append(dict(
            visit=visit, visible=bool(visible), descending=bool(descending), profile=profile,
            treatment=PROFILES[profile][0], gaps=gaps, alias_mask=alias_mask,
            invalid_mask=invalid_mask, dirty_mask=dirty_mask, flags=failed,
            ri=[ri_before, ri_after], mi=[mi_before, mi_after], backing_hash=backing_hash,
            demand_hash=demand_hash, data_errors=data_errors, tag_errors=tag_errors,
            beam_edge=dict(previous=c[0], beam=c[1], count=c[2:4]),
            before=c[4:7], count=c[7:10], after=c[10:13], opening_age=[lo, hi],
            issue=elapsed(c[7], c[8]), drain=elapsed(c[8], c[9]), total=elapsed(c[7], c[9]),
            checksums=dict(zip(CLOCK, c[13:19], strict=True)),
            tag_before=values[20:26], tag_after=values[26:32]))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags,
                physical=dict(demand=demand, alias=alias, scan=scan),
                cached=dict(spill=spill, live=live, code=code, loop=loop,
                            middle=middle, last_adjacent=last, mfc1=consumer),
                records=records, record_stride=record_stride, line=line, launch=launch,
                scan_hash=scan_hash, visits=visits)


def contrast(name, a, b):
    lo = max(a["opening_age"][0], b["opening_age"][0])
    hi = min(a["opening_age"][1], b["opening_age"][1])
    return dict(name=name, visit=a["visit"], visible=a["visible"], descending=a["descending"],
                treatment=a["treatment"], profile=a["profile"], reference=b["profile"], gaps=a["gaps"],
                matched=[lo, hi] if lo <= hi else None,
                **{k: a[k] - b[k] for k in ("issue", "drain", "total")})


def spacing_interaction(name, positive, negative):
    rows = positive + negative
    lo = max(r["opening_age"][0] for r in rows)
    hi = min(r["opening_age"][1] for r in rows)
    a = rows[0]
    return dict(name=name, visit=a["visit"], visible=a["visible"], descending=a["descending"],
                treatment=a["treatment"], profile=a["profile"], gaps=a["gaps"],
                matched=[lo, hi] if lo <= hi else None,
                **{k: sum(r[k] for r in positive) - sum(r[k] for r in negative)
                   for k in ("issue", "drain", "total")})


def contrasts(report):
    index = {(r["visit"], r["visible"], r["descending"], r["treatment"], r["gaps"]): r
             for r in report["visits"] if not r["flags"]}
    for key, a in index.items():
        visit, visible, descending, treatment, gaps = key
        group = visit, visible, descending
        if gaps:
            control = index.get(group + (treatment, 0))
            if control:
                yield contrast("spacing_minus_adjacent", a, control)
        if treatment in ("clean_alias", "invalid", "first_miss", "last_miss"):
            warm = index.get(group + ("resident", gaps))
            if warm:
                yield contrast("refill_minus_resident", a, warm)
        if treatment == "invalid" or treatment.startswith("dirty_"):
            control = index.get(group + ("clean_alias", gaps))
            if control:
                yield contrast("invalid_minus_clean" if treatment == "invalid" else "dirty_minus_clean", a, control)
        if visible:
            empty = index.get((visit, False, descending, treatment, gaps))
            if empty:
                yield contrast("visible_minus_empty", a, empty)
        if gaps == 7:
            related = [index.get(group + (treatment, g)) for g in (0, 1, 2, 4)]
            if all(related):
                base, *singles = related
                yield spacing_interaction("combined_minus_sum", [a, base, base], singles)
        if gaps and treatment in ("clean_alias", "invalid", "first_miss", "last_miss"):
            base = index.get(group + (treatment, 0))
            warm = index.get(group + ("resident", gaps))
            warm_base = index.get(group + ("resident", 0))
            if base and warm and warm_base:
                yield spacing_interaction("refill_spacing_interaction", [a, warm_base], [base, warm])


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
