#!/usr/bin/env python3
"""Decode #2509 PDR1 and compare the PI timing-register rewrite arms."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_pi_rom_word import STATE, elapsed
from check_pi_slow_tuple import TUPLES
from check_sp_cpu_timing import exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">150I")
ROW = Struct(">28I")
PROFILES = (4, 5)
HORIZON_PROFILES = (6, 7)
CONSUMER_PROFILES = (8, 9)
WRITES = ("none", "domain1", "domain2")
TUPLE_IDS = (0, 1, 6)
GAPS = {"cached": (0, 1, 2, 3, 4, 5, 6, 8, 12), "imem": (0, 1, 2)}
PLAN = [(t, site, gap, phase, write, load)
        for t in TUPLE_IDS
        for site, gaps in (*GAPS.items(), ("return", (0,)))
        for gap in gaps
        for phase, write, load in product(range(6), WRITES, (False,) if site == "return" else (False, True))]
HORIZON_SITES = ("straight", "cached-slot", "cached-target", "imem-slot", "imem-target", "straight-near")
CONSUMER_REGISTERS = {"dom1-rls": 3, "dom1-lat": 0, "dom2-rls": 7}
CONSUMER_PLAN = list(product(("cached", "imem"), CONSUMER_REGISTERS, ("near", "early"), range(6),
                             ("dependent", "independent", "one-gap"), (False, True)))


def halves(stamps):
    return elapsed(stamps[1], stamps[0]) - 1, elapsed(stamps[4], stamps[3]) - 1


def plan(version):
    if version >= 7:
        return CONSUMER_PLAN
    if version < 3:
        return PLAN
    sites = HORIZON_SITES if version >= 5 else HORIZON_SITES[:-1]
    return [(0, site, gap, phase, write, False)
            for site, gap, phase, write in product(sites, (0, 1, 2, 3, 4, 6, 8), range(6), WRITES[:2])]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2509, "PDR1"):
            raise ValueError("expected a #2509 PDR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PDR1 header")
    w = HEADER.unpack_from(raw)
    p = dict(zip(("magic version profile stride expected complete flags origin gate cached imem cart word "
                  "qualified restore_armed").split(), w))
    geometry = plan(p["version"])
    consumer = p["version"] >= 7
    profiles = CONSUMER_PROFILES if consumer else HORIZON_PROFILES if p["version"] >= 3 else PROFILES
    if (p["magic"] != 0x50445231 or p["version"] not in range(1, 9) or p["profile"] not in profiles
            or p["stride"] != ROW.size or p["expected"] != len(geometry) or p["complete"] > len(geometry)
            or len(raw) != HEADER.size + p["complete"] * ROW.size
            or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("invalid PDR1 header or selector")
    p.update(identity=w[15:20], saved=w[20:28], restored=w[28:36],
             imem_saved=w[36:76], imem_restored=w[76:116],
             before=dict(zip(STATE, w[116:127])), after=dict(zip(STATE, w[127:138])),
             observed=[w[i:i + 4] for i in range(138, len(w), 4)], mailbox=mailbox, rows=[])
    for index, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        cell, flags, clocks, body_clocks, domain, pi, sp, predicted = r[:8]
        if cell != (len(geometry) - 1 - index if p["profile"] == profiles[1] else index):
            raise ValueError(f"unexpected PDR1 cell {cell} at row {index}")
        if consumer:
            site, register, pre_tap, phase, use, load = geometry[cell]
            tuple_, gap, write = None, None, "none"
        else:
            tuple_, site, gap, phase, write, load = geometry[cell]
        stamps, edge, bank, inner = r[8:14], r[14:16], r[16:19], r[19:25]
        phase_halves = halves(stamps)
        realized = 2 * (elapsed(stamps[2], p["origin"]) % 3) + phase_halves[0]
        entry = elapsed(inner[0], stamps[2])
        body = elapsed(inner[3], inner[2])
        cut = elapsed(inner[5], inner[3]) if site != "return" else 0
        returned = elapsed(stamps[3], inner[5 if site != "return" else 3])
        age = (elapsed(stamps[2], edge[1]), elapsed(stamps[2], edge[0]))
        phase_ok = (phase == realized and exact_cycles(stamps) == clocks
                    and 0 < elapsed(edge[1], edge[0]) <= 80 and 384 <= age[0] <= 448
                    and elapsed(stamps[5], edge[0]) <= 2048
                    and (bank[0] ^ bank[1]) == 0x10000 and bank[1] == bank[2]
                    and (bank[1] & 0x30000) == 0x30000 and not ((bank[1] ^ p["before"]["ri"]) & ~0x10000))
        entry_cpu = return_cpu = None
        if site == "cached" and not consumer:
            inner_halves = halves(inner)
            phase_ok &= exact_cycles(inner) == body_clocks
            entry_cpu = 2 * entry + inner_halves[0] - phase_halves[0]
            return_cpu = 2 * returned + phase_halves[1] - inner_halves[1]
        pcs = None
        if consumer:
            base = p[site]
            pcs = dict(pre=base + (0x5C if pre_tap == "early" else 0x68), offer=base + 0x6C,
                       consumer=base + (0x74 if use == "one-gap" else 0x70), post=base + 0x78)
        elif site in HORIZON_SITES:
            landing = p["cached"] if site.startswith("cached-") else p["imem"]
            landing += 0x60 if site.startswith("straight") else 0x80
            first_post = landing
            if site.endswith("-slot"):
                first_post = p["imem"] + 0x5C
            if site == "straight-near":
                first_post = p["imem"] + 0x58
            readback = p["version"] >= 5
            pcs = dict(offer=p["imem"] + 0x58 - (gap + 1) * 4, jump_slot=p["imem"] + 0x58,
                       first_post=first_post, pre_drain=landing + (8 if readback else 12),
                       drain=landing + (12 if readback else 16), post_drain=landing + 20)
        p["rows"].append(dict(
            cell=cell, tuple=tuple_, site=site, gap=gap, phase=phase, write=write, load=load,
            clocks=clocks, cached_body_clocks=body_clocks if site == "cached" and not consumer else None, expected=predicted,
            entry_count=entry, body_count=body, close_count=cut, return_count=returned,
            pre_to_post_count=elapsed(inner[4], inner[3]) if consumer else None,
            pre_drain_count=elapsed(inner[4], inner[3]) if not consumer and site in HORIZON_SITES else None,
            drain_count=elapsed(inner[5], inner[4]) if not consumer and site in HORIZON_SITES else None,
            entry_clocks=entry_cpu, return_clocks=return_cpu, stamps=stamps, halves=phase_halves,
            edge=edge, bank=bank, inner=inner, bank_age=age, bank_end=elapsed(stamps[5], edge[0]),
            phase_ok=bool(phase_ok), flags=flags, domain_after=domain, pi=pi, sp=sp,
            word=r[25], used=r[26], write_value=r[27], pcs=pcs,
            drain_value=r[26] ^ r[25] ^ 0x41A5 if 5 <= p["version"] < 7 else None,
        ))
        if consumer:
            p["rows"][-1].update(register=register, pre_tap=pre_tap, use=use)
    return p


TIMINGS = ("clocks", "entry_count", "body_count", "close_count", "return_count",
           "entry_clocks", "cached_body_clocks", "return_clocks", "pre_drain_count", "drain_count", "pre_to_post_count")


def difference(a, b):
    return {k: a[k] - b[k] for k in TIMINGS if a.get(k) is not None and b.get(k) is not None}


def compare(p):
    if p["version"] >= 7:
        return compare_consumer(p)
    by_cell = {(r["tuple"], r["site"], r["gap"], r["phase"], r["write"], r["load"]): r for r in p["rows"]}
    result = []
    for t, site, gap, phase, write, load in plan(p["version"]):
        if load:
            continue
        key = (t, site, gap, phase)
        sham, none = (by_cell.get((*key, treatment, False)) for treatment in (write, "none"))
        if sham is None or none is None:
            continue
        out = dict(tuple=t, site=site, gap=gap, phase=phase, write=write,
                   no_load_minus_no_write=difference(sham, none))
        active, base_load = (by_cell.get((*key, treatment, True)) for treatment in (write, "none"))
        if active is not None and base_load is not None:
            out["load_minus_sham"] = difference(active, sham)
            out["load_minus_no_write"] = difference(active, base_load)
            out["interaction"] = difference(out["load_minus_no_write"], out["no_load_minus_no_write"])
        result.append(out)
    return result


def compare_consumer(p):
    rows = {(r["site"], r["register"], r["pre_tap"], r["phase"], r["use"], r["load"]): r for r in p["rows"]}
    result = []
    for site, register, pre_tap, phase, use, load in CONSUMER_PLAN:
        if not load:
            continue
        cohort = (site, register, pre_tap, phase)
        treated = rows.get((*cohort, use, True))
        sham = rows.get((*cohort, use, False))
        independent = rows.get((*cohort, "independent", True))
        independent_sham = rows.get((*cohort, "independent", False))
        if any(row is None for row in (treated, sham, independent, independent_sham)):
            continue
        load_delta = difference(treated, sham)
        independent_delta = difference(independent, independent_sham)
        out = dict(site=site, register=register, pre_tap=pre_tap, phase=phase, use=use,
                   load_minus_nop=load_delta, nop_minus_independent=difference(sham, independent_sham),
                   load_minus_independent=difference(treated, independent),
                   dependency_interaction={k: v - independent_delta[k] for k, v in load_delta.items()})
        if pre_tap == "early":
            for key, row, active in (("nop", sham, False), ("load", treated, True)):
                near = rows.get((site, register, "near", phase, use, active))
                if near is not None:
                    out[f"early_minus_near_{key}"] = difference(row, near)
        result.append(out)
    return result


def check(p):
    if p["flags"] or p["complete"] != len(plan(p["version"])) or (p["mailbox"] and not passing_result(p["mailbox"])):
        raise ValueError(f"PDR1 failed or incomplete, flags {p['flags']:#x}, {p['complete']} rows")
    if not p["restore_armed"] or p["saved"] != p["restored"] or p["imem_saved"] != p["imem_restored"]:
        raise ValueError("PDR1 device restoration failed")
    if p["version"] >= 7:
        tuples = [(0, 0, 0, 0)] * 3
    else:
        tuples = [TUPLES[0], (0, 0, 0, 0), (0, 0, 0, 0)] if p["version"] >= 3 else [TUPLES[i] for i in TUPLE_IDS]
    if [tuple(v) for v in p["observed"]] != tuples:
        raise ValueError("PDR1 Domain 1 tuple readback failed")
    for r in p["rows"]:
        if r["flags"] or not r["phase_ok"] or r["pi"] & 15 or r["sp"] != p["before"]["sp"]:
            raise ValueError(f"PDR1 visit {r['cell']} failed")
        if p["version"] >= 7:
            saved = p["saved"][CONSUMER_REGISTERS[r["register"]]]
            if (r["domain_after"], r["write_value"], r["word"], r["used"]) != (saved, saved, saved, saved ^ 0x41A5):
                raise ValueError(f"PDR1 visit {r['cell']} has incorrect PI read or XOR")
            if p["version"] >= 8 and r["clocks"] != r["expected"]:
                raise ValueError(f"PDR1 visit {r['cell']} missed its enclosing clock count")
            continue
        release = p["saved"][7] if r["write"] == "domain2" else TUPLES[r["tuple"]][3]
        word = p["word"] if r["load"] else 0x2d7e
        used = word ^ 0x41A5 ^ (release if p["version"] >= 5 else 0)
        if (r["domain_after"] != release or r["write_value"] != release or r["word"] != word
                or r["site"] != "return" and r["used"] != used):
            raise ValueError(f"PDR1 visit {r['cell']} has incorrect readback")
        if p["version"] in (2, 4, 6) and (p["qualified"] or not r["load"]) and r["clocks"] != r["expected"]:
            raise ValueError(f"PDR1 visit {r['cell']} missed its enclosing clock count")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    reports = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = compare(p)
        reports[str(path)] = p
    print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
