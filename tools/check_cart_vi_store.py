#!/usr/bin/env python3
"""Check #2471 CVS1 packets and compare phase-matched timing in CPU clocks."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s53I")
ROW = Struct(">47I")
ROUTES = ("cartridge", "cached")
ARMS = ("sham", "load", "independent", "dependent")
REGS = dict(control=0xa4400000, vsync=0xa4400018, hsync=0xa440001c,
            leap=0xa4400020, width=0xa4400008, pi_status=0xa4600010)
VI = (0, 525, 3093, 0x0c150c15, 320)
SHAPES = [(reg, pairs) for reg, pairs in product(REGS, (1, 4))] + [("mixed", 4)]
PLAN = [(route, *shape, arm, phase) for route, shape, arm, phase
        in product(ROUTES, SHAPES, ARMS, range(6))]
STRIDE = 1536
CACHED = 0x801a6400
DOM1 = (0x40, 0x12, 7, 3)


def decode_rows(data, plan, reverse, tag):
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data)):
        cell, errors, clocks = w[:3]
        if cell != (len(plan) - 1 - i if reverse else i):
            raise ValueError(f"Unexpected {tag} visit {i}")
        stamps, taps, edge, ri = w[30:36], w[36:38], w[38:40], w[40:42]
        rows.append(dict(
            cell=cell, flags=errors, clocks=clocks, **plan[cell],
            beam=w[3:5], mi=w[5:7], pi=w[7:9], sp=w[9:11], settled=w[11:19],
            entry=w[19], origin=w[20], phase_input=w[21], addresses=w[22:26], expected=w[26:30],
            stamps=stamps, taps=taps, edge=edge, ri=ri, after=w[42], reads=w[43:47],
            bank_age=(relative(stamps[2], edge[1]), relative(stamps[2], edge[0])),
            end_age=relative(w[42], edge[0]), entry_count=relative(taps[0], stamps[2]),
            body_count=relative(taps[1], taps[0]), return_count=relative(stamps[3], taps[1]),
        ))
    return rows


def decode_packet(data, tag, profiles, plan):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2471, tag):
            raise ValueError(f"Expected a #2471 {tag} mailbox")
    if len(data) < HEADER.size:
        raise ValueError(f"Truncated {tag} header")
    (magic, version, profile, expected, complete, flags, stride,
     rom, bias, origin, qualified, *extra) = HEADER.unpack_from(data)
    if (magic != tag.encode("ascii") or version != 1 or profile not in profiles or expected != len(plan)
            or complete > expected or stride != ROW.size or len(data) != HEADER.size + complete * stride
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError(f"Invalid {tag} layout or selector")
    rows = decode_rows(data[HEADER.size:], plan, profile != profiles[0], tag)
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                rom=rom, bias=bias, origin=origin, qualified=qualified, vi=tuple(extra[:5]),
                identity=tuple(extra[5:10]), timing=tuple(tuple(extra[k:k + 8]) for k in (10, 18, 26)),
                saved_imem=tuple(extra[34:42]), domain_set=extra[42], mailbox=mailbox, rows=rows)


def decode(data):
    labels = ("route", "reg", "pairs", "arm", "phase")
    return decode_packet(data, "CVS1", (4, 5), [dict(zip(labels, case)) for case in PLAN])


def aperture(rows):
    lo = max(r["bank_age"][0] for r in rows)
    hi = min(r["bank_age"][1] for r in rows)
    return (lo, hi) if lo <= hi and len({r["ri"] for r in rows}) == 1 else None


def check_state(packet, tag):
    saved, live, restored = packet["timing"]
    sig, _, _, fw, revision = packet["identity"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["mailbox"])
            or packet["vi"] != VI or packet["domain_set"] != 1 or saved != restored
            or live[:4] != DOM1 or live[4:] != saved[4:]
            or packet["qualified"] != ((sig, fw, revision) == (0x53437632, 0x00020014, 2))
            or packet["rom"] % 512 or not 0x10000000 <= packet["rom"] < 0x14000000
            or packet["bias"] % 48 or not 0 <= packet["bias"] < STRIDE):
        raise ValueError(f"{tag} incomplete or rejected by ROM, flags {packet['flags']:#x}")


def valid_row(r, origin):
    return (
        not r["flags"] and r["origin"] == origin and r["phase_input"] == r["phase"]
        and r["pi"][0] == r["pi"][1] and not r["pi"][0] & 15 and r["mi"][0] == r["mi"][1]
        and r["sp"][0] == r["sp"][1] and r["sp"][0] & 13 == 1
        and r["ri"][0] == r["ri"][1] and r["ri"][0] & 0x30000 == 0x30000
        and 512 <= r["bank_age"][0] <= 640 and 0 <= r["bank_age"][1] - r["bank_age"][0] <= 128
        and 0 <= r["end_age"] < 2910 and r["clocks"] == cycles(r["stamps"])
        and r["phase"] == launch_phase(r["stamps"], origin)
    )


def check(packet):
    check_state(packet, "CVS1")
    for r in packet["rows"]:
        reg, pairs, arm = r["reg"], r["pairs"], r["arm"]
        regs = tuple(REGS)[:4] if reg == "mixed" else (reg,) * 4
        values = dict(zip(REGS, (*VI, r["pi"][0])))
        expected = tuple(values[k] for k in regs)
        settled = tuple(expected[i - 2] if arm in ARMS[2:] and 2 <= i < 2 + pairs
                        else 0xd04a1e83 ^ (0x231 * i) for i in range(8))
        variant = ARMS.index(arm) + len(ARMS) * (pairs == 4)
        cart = packet["rom"] + 0xa0000000 + variant * STRIDE
        if (not valid_row(r, packet["origin"])
                or r["entry"] != (cart if r["route"] == "cartridge" else CACHED)
                or r["addresses"] != tuple(REGS[k] for k in regs)
                or r["expected"] != expected or r["reads"] != expected or r["settled"] != settled):
            raise ValueError(f"CVS1 row {r['cell']} failed")
    if any(x["bank_age"] is None for x in contrasts(packet)):
        raise ValueError("CVS1 arm apertures do not intersect")


def contrasts(packet):
    index = {PLAN[r["cell"]]: r for r in packet["rows"]}
    for route, (reg, pairs), phase in product(ROUTES, SHAPES, range(6)):
        arms = [index.get((route, reg, pairs, arm, phase)) for arm in ARMS]
        if any(r is None for r in arms):
            continue
        yield dict(route=route, reg=reg, pairs=pairs, phase=phase, bank_age=aperture(arms), bank=arms[0]["ri"],
                   clocks=dict(zip(ARMS, (r["clocks"] for r in arms))),
                   body_count=dict(zip(ARMS, (r["body_count"] for r in arms))),
                   load=arms[1]["clocks"] - arms[0]["clocks"],
                   store_given_load=arms[2]["clocks"] - arms[1]["clocks"],
                   dependent=arms[3]["clocks"] - arms[2]["clocks"])


def difference(left, right):
    """Signed left-minus-right contrasts for quartets sharing one BANK aperture."""
    if left["bank_age"] is None or right["bank_age"] is None or left["bank"] != right["bank"]:
        return None
    lo = max(left["bank_age"][0], right["bank_age"][0])
    hi = min(left["bank_age"][1], right["bank_age"][1])
    if lo > hi:
        return None
    return dict(bank_age=(lo, hi), **{k: left[k] - right[k] for k in ("load", "store_given_load", "dependent")})


def compare(arms):
    index = {(r["route"], r["reg"], r["pairs"], r["phase"]): r for r in arms}
    length = []
    issuer = []
    for key, row in index.items():
        route, reg, pairs, phase = key
        if pairs == 4 and reg != "mixed":
            short = index.get((route, reg, 1, phase))
            if short:
                length.append(dict(route=route, reg=reg, phase=phase, four_minus_one=difference(row, short)))
        if route == "cartridge":
            cached = index.get(("cached", reg, pairs, phase))
            if cached:
                issuer.append(dict(reg=reg, pairs=pairs, phase=phase, cart_minus_cached=difference(row, cached)))
    return length, issuer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--raw", action="store_true", help="Export measurements even if the ROM verdict fails")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    output = []
    for path in args.packet:
        packet = decode(path.read_bytes())
        if not args.raw:
            check(packet)
        packet["contrasts"] = list(contrasts(packet))
        packet["length"], packet["issuer"] = compare(packet["contrasts"])
        output.append(packet)
    if args.json:
        print(json.dumps(output, indent=2))
    else:
        for path, packet in zip(args.packet, output):
            print(f"{path}: CVS1 selector {packet['profile']}, {packet['complete']}/{packet['expected']} "
                  f"visits, flags {packet['flags']:#x}; contrasts in CPU clocks")
            for case in packet["contrasts"]:
                print(f"{case['route']:9} {case['reg']:9} {case['pairs']} pair(s) phase {case['phase']} "
                      f"LW {case['load']:+4} SW|LW {case['store_given_load']:+4} dep {case['dependent']:+4}")


if __name__ == "__main__":
    main()
