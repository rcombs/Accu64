#!/usr/bin/env python3
"""Decode PWL1's matched runtime PI word loops and startup intercepts."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_ifetch_sp_copy import ARMS, aperture
from check_pi_read_admission import passing_result
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">52I")
ROW = Struct(">31I")
TUPLES = ((0x40, 0x12, 7, 3), (0x50, 0x12, 7, 3), (0x40, 0x1A, 7, 3),
          (0x50, 0x1A, 7, 3), (0x41, 0x12, 7, 3))
SITES = (0xA4000800, 0xA4001800, 0x801EA800)
KEY = ("tuple", "pc", "phase", "count", "seam", "arm")
TERMS = ("load_minus_alu", "store_minus_alu", "copy_minus_store")


def schedule(profile):
    if profile not in (0, 1, 2, 3):
        raise ValueError("Unknown PWL1 selector")
    compact = profile in (0, 3)
    cuts = list(product((0,) if compact else range(6), (4, 16), (0,),
                        (0, 1, 2, 4) if compact else range(5)))
    if not compact:
        cuts.extend((phase, count, seam, arm) for phase in (0, 3)
                    for count, seam in ((1, 0), (64, 0), (64, 1)) for arm in range(5))
    plan = [(timing, site, *cut) for timing in range(4 if compact else 5)
            for site in SITES for cut in cuts]
    return plan[::-1] if profile == 2 else plan


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
    (magic, version, profile, stride, expected, complete, flags, origin, runner, cart, first,
     dest, page, compare_a, compare_b, busy_a, busy_b, armed, qualified, *words) = HEADER.unpack_from(raw)
    plan = schedule(profile)
    if (magic, version, stride, expected) != (0x50574C31, 1, ROW.size, len(plan)) or (
            runner, dest, page) != (0x801EA000, 0xA4000400, 512) or complete > expected or (
            len(raw) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid PWL1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4054, profile, 0):
        raise ValueError("PWL1 mailbox and header disagree")
    rows = []
    for index, (tuple_id, *w) in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        pc, phase, address, count, arm = w[:5]
        seam = int(address != cart)
        if (tuple_id, pc, phase, count, seam, arm) != plan[index] or address != cart + 384 * seam:
            raise ValueError(f"PWL1 row {index} differs from its plan")
        opening, closing, edge = w[7:10], w[10:13], w[13:15]
        seed, prime, ledger, entry, drain, checksum, vi, done, terminal = w[17:26]
        rows.append(dict(index=index, tuple=tuple_id, pc=pc, phase=phase, count=count, seam=seam,
                         source=address, arm=ARMS[arm], flags=w[5], outer_clocks=w[6], open=opening,
                         close=closing, edge=edge, ri=w[15:17], seed=seed, prime=prime, ledger=ledger,
                         entry=entry, terminal=terminal, drain=drain, checksum=checksum, vi=vi, done=done,
                         sp=w[26:28], pi=w[28:30], entry_count=relative(entry, opening[2]),
                         body_count=relative(terminal, entry), drain_count=relative(drain, terminal),
                         return_count=relative(closing[0], drain),
                         bank_age=[relative(opening[2], edge[1]), relative(opening[2], edge[0])]))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                cart=cart, first=first, identity=words[:5], armed=armed, qualified=bool(qualified),
                saved=words[5:9], restored=words[29:33],
                observed=[words[9+i*4:13+i*4] for i in range(5)],
                busy=[busy_a, busy_b], compare=[compare_a, compare_b],
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    if (packet["flags"] or packet["expected"] != packet["complete"] or not packet["armed"]
            or packet["saved"] != packet["restored"] or any(packet["busy"])
            or len(set(packet["compare"])) != 1 or not passing_result(packet["result"])
            or packet["cart"] & 511 or packet["cart"] >> 28 != 0xB):
        raise ValueError(f"PWL1 rejected or incomplete, flags {packet['flags']:#x}")
    groups = {}
    for row in packet["rows"]:
        count = row["count"]
        first = 0x39A25504 + (packet["first"] + row["seam"] * 96) * 0x26F
        total = (count * first + count * (count - 1) // 2 * 0x26F if row["arm"] in ("load", "independent", "copy")
                 else count * 0x9B6239D5)
        if (row["flags"] or not row["done"] or row["vi"] or row["seed"] != count
                or row["prime"] != 0x9B6239D5 or row["ledger"] != 0xBE5819F3
                or row["checksum"] != total & 0xffffffff or row["sp"][0] & 13 != 1
                or len(set(row["sp"])) != 1 or any(x & 15 for x in row["pi"])
                or row["ri"][0] & 0x30000 != 0x30000 or (row["ri"][0] ^ row["ri"][1]) & ~0x10000
                or not 384 <= row["bank_age"][0] <= row["bank_age"][1] <= 512
                or row["outer_clocks"] != cycles(row["open"] + row["close"])
                or row["phase"] != launch_phase(row["open"], packet["origin"])
                or tuple(packet["observed"][row["tuple"]]) != TUPLES[row["tuple"]]):
            raise ValueError(f"PWL1 row {row['index']} failed a guard")
        groups.setdefault((row["pc"], row["phase"]), []).append(row)
    if any(aperture(group) is None for group in groups.values()):
        raise ValueError("PWL1 opening brackets do not intersect")


def analyze(rows):
    clocks = {tuple(r[k] for k in KEY): r["outer_clocks"] for r in rows if r["done"]}
    groups = sorted({key[:3] for key in clocks})
    results = {}
    for group in groups:
        points = {}
        totals = {}
        for count, seam in ((1, 0), (4, 0), (16, 0), (64, 0), (64, 1)):
            arms = {arm: clocks.get((*group, count, seam, arm)) for arm in ARMS}
            alu, load, store, independent, copy = (arms[arm] for arm in ARMS)
            if None in (alu, load, store, copy):
                continue
            terms = dict(zip(TERMS, (load - alu, store - alu, copy - store), strict=True))
            if independent is not None:
                terms.update(load_store_interaction=independent - load - store + alu,
                             dependent_use=copy - independent)
            points[count, seam] = terms
            totals[count, seam] = {name: value for name, value in arms.items() if value is not None}
        if (4, 0) not in points or (16, 0) not in points:
            continue
        y4, y16 = points[4, 0], points[16, 0]
        arms4, arms16 = totals[4, 0], totals[16, 0]
        slope = {name: (y16[name] - y4[name]) / 12 for name in y4}
        result = dict(tuple=group[0], pc=group[1], phase=group[2],
                      slope_4_to_16=slope, intercept={k: (4 * y4[k] - y16[k]) / 3 for k in slope},
                      arm_slope_4_to_16={k: (arms16[k] - arms4[k]) / 12 for k in arms4},
                      arm_intercept={k: (4 * arms4[k] - arms16[k]) / 3 for k in arms4},
                      points=[dict(count=n, seam=s, clocks=totals[n, s], **value)
                              for (n, s), value in points.items()])
        if (64, 0) in points and (64, 1) in points:
            y64, seam = points[64, 0], points[64, 1]
            result["boundary"] = {k: seam[k] - y64[k] for k in y64}
            result["slope_16_to_64"] = {name: (y64[name] - y16[name]) / 48 for name in y16}
        results[group] = result
    interactions = []
    for _, pc, phase in (group for group in results if group[0] == 0):
        observed = [results.get((t, pc, phase)) for t in range(4)]
        if None in observed:
            continue
        deltas = {}
        for name in TERMS:
            base, lat, pwd, both = [
                next(p[name] for p in entry["points"] if p["count"] == 16) -
                next(p[name] for p in entry["points"] if p["count"] == 4)
                for entry in observed
            ]
            deltas[name] = dict(lat=(lat - base) / 12, pwd=(pwd - base) / 12,
                                both=(both - base) / 12,
                                interaction=(both - lat - pwd + base) / 12)
        interactions.append(dict(pc=pc, phase=phase, slope_delta=deltas))
    return dict(cells=list(results.values()), tuple_contrasts=interactions)


def compare(packet, reference):
    other_rows = {tuple(r[k] for k in KEY): r for r in reference["rows"] if r["done"]}
    rows = []
    for row in packet["rows"]:
        key = tuple(row[k] for k in KEY)
        other = other_rows.get(key)
        if other and row["done"]:
            rows.append(dict(key=key, bank_age=aperture([row, other]),
                             delta={field: row[field] - other[field]
                                    for field in ("outer_clocks", "entry_count", "body_count",
                                                  "drain_count", "return_count")}))
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    packet["analysis"] = analyze(packet["rows"])
    if args.compare:
        packet["comparison"] = compare(packet, decode(args.compare.read_bytes()))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
