#!/usr/bin/env python3
"""Decode FDO1 and compare dirty-pair apertures across programmed VI origins."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_first_dirty_pair_history import CUTS, HEADER_FIELDS, ROW_FIELDS, decode_row, exact_clocks, udelta
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2450, 0x46444F31
HEADER = struct.Struct(">197I")
ROW = struct.Struct(">98I")
PLACEMENTS = ("b_region", "a_region", "other_half_b", "remote")
PROFILES = ("passing", "empty", "b_same")
ORIGINS = (0x1CED80, 0x21ED80, 0x0D6D80, 0x4DED80)
INTERVALS = ("store", "pair", "one", "two", "after_store_to_pair", "after_pair_to_one", "second")


def schedule(full):
    if not full:
        for placement, dirty, visit, phase in product((0, 3), range(2), range(3), range(2)):
            yield visit, 2, 0, phase, dirty, placement
        return
    cells = list(product(range(3), range(4), range(4), range(2), range(2)))
    for visit in range(2):
        for profile, placement, cut, dirty, phase in cells[::1 if not visit else -1]:
            yield visit, cut, profile, phase, dirty, placement


def decode(raw):
    box = None
    if raw.startswith(b"ASMB"):
        box, raw = decode_mailbox(raw)
        if (box["id"], box["raw_magic"]) != (ID, "FDO1"):
            raise ValueError("expected the #2450 FDO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated FDO1 header")
    w = HEADER.unpack_from(raw)
    names = HEADER_FIELDS[:7] + ["full"] + HEADER_FIELDS[7:]
    report = dict(zip(names, w[:21], strict=True))
    visits = list(schedule(report["full"]))
    if (report["magic"], report["version"], report["stride"], report["count"]) != (MAGIC, 1, ROW.size, len(visits)):
        raise ValueError("incorrect FDO1 identity")
    if report["full"] not in (0, 1) or (box and report["full"] != box["parameter"]):
        raise ValueError("incorrect FDO1 profile")
    if report["done"] > report["count"] or len(raw) != HEADER.size + report["done"] * ROW.size:
        raise ValueError("incorrect FDO1 packet length")
    video = [w[i:i + 14] for i in range(29, len(w), 14)]
    report.update(mailbox=box, origins=w[21:25], screen_hash=w[25:29], video=video, rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        placement, before, after = words[:3]
        r = decode_row(words[3:96])
        if tuple(r[k] for k in ROW_FIELDS[:5]) + (placement,) != visits[i]:
            raise ValueError(f"incorrect FDO1 schedule at row {i}")
        r.update(sequence=i, placement=placement, origin_before=before, origin_after=after,
                 prep_edge=words[96:98])
        r["prep_opening"] = [udelta(r["prep"][0], edge) for edge in reversed(r["prep_edge"])]
        report["rows"].append(r)
    return report


def check(p):
    if p["flags"] or p["done"] != p["count"] or (p["mailbox"] and p["mailbox"]["status"]):
        failed = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"FDO1 flags {p['flags']:#x}, {p['done']} visits, failed {failed[:20]}")
    if p["mailbox"]:
        kind, *values = p["mailbox"]["result"]
        value, lo, hi = ((v - (1 << 32) if v & (1 << 31) else v) for v in values)
        if kind not in (1, 8) or not lo <= value <= hi:
            raise ValueError(f"FDO1 console verdict {kind}, expected {lo}…{hi}, got {value}")
    if p["origins"] != ORIGINS:
        raise ValueError("unexpected FDO1 VI origin placement")
    for r in p["rows"]:
        s = r["stamps"]
        phase = 2 * (udelta(s[2], r["origin"]) % 3) + udelta(s[1], s[0]) - 1
        origin = ORIGINS[r["placement"]]
        video = p["video"][r["profile"] * 4 + r["placement"]]
        slot = r["phase"] if p["full"] else r["phase"] + 2 * r["pass_index"]
        if (r["flags"] or exact_clocks(s) != r["clocks"] or phase != r["phase"]
                or r["beam"][1] != 192 + 24 * slot or r["origin_before"] != origin
                or r["origin_after"] != origin or video[1] != origin or video[9]
                or video[10] != (0x03FF0000 if r["profile"] == 1 else 0x002501FF)):
            raise ValueError(f"incorrect FDO1 sample at row {r['sequence']}")


def common(rows, field):
    lo = max(r[field][0] for r in rows)
    hi = min(r[field][1] for r in rows)
    return [lo, hi] if lo <= hi and len({r["beam"][1] for r in rows}) == 1 else None


def describe(interval, arms, refs=()):
    all_arms = (*arms, *refs)
    resident, dirty = (r["clocks"] for r in arms[:2])
    if len(arms) == 4:
        resident = arms[2]["clocks"] - resident
        dirty = arms[3]["clocks"] - dirty
    r = dict(interval=interval, opening=common(all_arms, "opening"),
             prep_opening=common(all_arms, "prep_opening"),
             preparation_ages=[v["prep_age"] for v in all_arms],
             ri=[(v["ri_pre"], v["ri_post"]) for v in all_arms],
             resident=resident, dirty=dirty, dirty_cost=dirty - resident,
             sequences=[v["sequence"] for v in arms])
    if refs:
        prior = describe(interval, refs)
        r.update(reference_sequences=prior["sequences"], reference_dirty_cost=prior["dirty_cost"],
                 signed_delta=r["dirty_cost"] - prior["dirty_cost"])
    return r


def contrasts(p):
    rows = {(r["pass_index"], r["phase"], r["profile"], r["placement"], r["cut"], r["dirty"]): r
            for r in p["rows"] if not r["flags"]}
    pairs = tuple([(i,) for i in range(4)] + [(0, 1), (1, 2), (2, 3)])

    def samples(keys, cuts):
        return [rows.get((*keys, cut, dirty)) for cut in cuts for dirty in range(2)]

    for visit, phase, profile, placement in sorted({identity[:4] for identity in rows}):
        arm_keys = (visit, phase, profile, placement)
        cohort = dict(pass_index=visit, phase=phase, profile=PROFILES[profile],
                      placement=PLACEMENTS[placement])
        for interval, cuts in zip(INTERVALS, pairs, strict=True):
            arms = samples(arm_keys, cuts)
            if any(r is None for r in arms):
                continue
            yield dict(cohort, comparison="dirty_minus_resident", **describe(interval, arms))
            if placement:
                refs = samples((visit, phase, profile, 0), cuts)
                if all(r is not None for r in refs):
                    yield dict(cohort, comparison="origin_minus_b_region", **describe(interval, arms, refs))
            if profile:
                refs = samples((visit, phase, 0, placement), cuts)
                if all(r is not None for r in refs):
                    yield dict(cohort, comparison="profile_minus_passing", **describe(interval, arms, refs))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        data = decode(path.read_bytes())
        if args.check:
            check(data)
        data["contrasts"] = list(contrasts(data))
        if not args.rows:
            del data["rows"]
        output[str(path)] = data
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
