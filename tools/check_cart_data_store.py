#!/usr/bin/env python3
"""Decode #2471 CDS1 cartridge fetch, cartridge LW and local SW timing."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s44I")
ROW = Struct(">33I")
ARMS = ("alu", "load", "store", "both", "dependent")
ROUTES = ("mapped", "direct", "mapped-cold")
SHAPES = ("single-adjacent", "single-gap", "unrolled-adjacent", "unrolled-gap", "loop")
METRICS = ("clocks", "entry_count", "prefix_count", "final_count", "return_count")
WORD = 0xb85e2167


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2471, "CDS1"):
            raise ValueError("Expected a #2471 CDS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CDS1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, origin, rom, source, bias,
     alias, horizontal, qualified, mapped, *extra) = HEADER.unpack_from(data)
    routes = ROUTES[:2] if version == 1 else ROUTES
    plan = [(route, shape, arm, phase) for route, shape in product(routes, SHAPES)
            for arm in (ARMS[:4] if shape == "loop" else ARMS) for phase in range(6)]
    if (magic != b"CDS1" or version not in (1, 2) or profile not in (2, 3)
            or len(data) != HEADER.size + complete * ROW.size
            or expected != len(plan) or complete > expected or stride != ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid CDS1 layout or selector")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, errors, physical, clocks = w[:4]
        entry, read, anchor, phase = w[10:14]
        stamps, taps, edge, bank = w[14:20], w[20:23], w[23:25], w[25:27]
        after, value, tag = w[27:30]
        if cell != (i if profile == 2 else len(plan) - 1 - i):
            raise ValueError(f"Unexpected CDS1 visit {i}")
        route, shape, arm, expected_phase = plan[cell]
        single = shape.startswith("single")
        groups = 1 if single else 2 if shape == "loop" else 3
        variant = 10 if shape == "loop" else 5 if shape.endswith("gap") else 0
        variant += ARMS.index(arm)
        first = taps[1] if single else taps[0]
        rows.append(dict(cell=cell, arm=arm, route=route, shape=shape, groups=groups, phase=expected_phase,
                         phase_input=phase, physical=physical, entry=entry, source=read, origin=anchor,
                         clocks=clocks, flags=errors, variant=variant,
                         mi=w[4:6], pi=w[6:8], sp=w[8:10], stamps=stamps, taps=taps, edge=edge, ri=bank,
                         after=after, value=value, tag=tag, sink=w[30:],
                         bank_age=(relative(stamps[2], edge[1]), relative(stamps[2], edge[0])),
                         end_age=relative(after, edge[0]), entry_count=relative(first, stamps[2]),
                         prefix_count=relative(taps[1], first), final_count=relative(taps[2], taps[1]),
                         return_count=relative(stamps[3], taps[2])))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags, runner=runner,
                origin=origin, rom=rom, source=source, bias=bias, alias=alias, horizontal=horizontal,
                qualified=qualified, mapped=mapped, identity=tuple(extra[:5]),
                timing=tuple(tuple(extra[k:k + 8]) for k in (5, 13, 21)), rows=rows,
                mailbox=mailbox)


def aperture(rows):
    lo = max(r["bank_age"][0] for r in rows)
    hi = min(r["bank_age"][1] for r in rows)
    return (lo, hi) if lo <= hi and len({r["ri"] for r in rows}) == 1 else None


def key(row):
    return tuple(row[k] for k in ("route", "shape", "phase"))


def check(packet):
    saved, live, restored = packet["timing"]
    sig, _, _, fw, revision = packet["identity"]
    rom, source = packet["rom"], packet["source"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or packet["mapped"] != 1
            or packet["horizontal"] != 3093 or not passing_result(packet["mailbox"])
            or saved != restored or live[:4] != (0x40, 0x12, 7, 3) or live[4:] != saved[4:]
            or packet["qualified"] != ((sig, fw, revision) == (0x53437632, 0x00020014, 2))
            or rom % 512 or source % 512 != 4 or not 0x10000000 <= rom < 0x14000000
            or packet["alias"] != 0x04000000 + rom % 4096):
        raise ValueError(f"CDS1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        word = WORD if r["arm"] in ("store", "both", "dependent") else None
        initial = tuple(0xd04a1e83 ^ (0x231 * i) for i in (2, 3, 4))
        dest = tuple(word if word is not None and (r["groups"] == 3 or i == 2) else old
                     for i, old in enumerate(initial))
        loaded = WORD * r["groups"] if r["arm"] in ("load", "both", "dependent") else 0
        physical = rom + r["variant"] * 4096
        pc = physical + 0xa0000000 if r["route"] == "direct" else packet["alias"]
        if (r["flags"] or r["phase"] != r["phase_input"] or r["origin"] != packet["origin"]
                or r["physical"] != physical or r["entry"] != pc + (36 if r["groups"] == 1 else 0)
                or r["source"] != source + 0xa0000000 or r["tag"] != 0x6270 + r["variant"]
                or r["value"] != loaded & 0xffffffff or r["sink"] != dest
                or r["pi"][0] != r["pi"][1] or r["pi"][0] & 15 or r["mi"][0] != r["mi"][1]
                or r["sp"][0] != r["sp"][1] or r["sp"][0] & 13 != 1
                or r["ri"][0] != r["ri"][1] or r["ri"][0] & 0x30000 != 0x30000
                or not 512 <= r["bank_age"][0] <= 640 or r["bank_age"][1] - r["bank_age"][0] > 128
                or r["end_age"] >= 2910 or r["clocks"] != cycles(r["stamps"])
                or r["phase"] != launch_phase(r["stamps"], packet["origin"])):
            raise ValueError(f"CDS1 row {r['cell']} failed")
    if any(x["bank_age"] is None for x in contrasts(packet)):
        raise ValueError("CDS1 arm apertures do not intersect")
    if packet["version"] == 2:
        if any(x["bank_age"] is None for x in (*slopes(packet), *entry_controls(packet))):
            raise ValueError("CDS1 length or issuer apertures do not intersect")
        if packet["qualified"]:
            for c in contrasts(packet):
                if c["interaction"]["clocks"] or (c["dependency"] and c["dependency"]["clocks"]):
                    raise ValueError(f"CDS1 nonzero enclosing interaction at {c['case']}")
            for c in entry_controls(packet):
                if c["delta"]["clocks"] != (3 if c["case"][0] == "mapped-cold" else 0):
                    raise ValueError(f"CDS1 unexpected entry control at {c['case']}")


def contrasts(packet):
    arms = {}
    for r in packet["rows"]:
        arms.setdefault(key(r), {})[r["arm"]] = r
    for case, a in arms.items():
        if any(arm not in a for arm in ARMS[:4]):
            continue
        alu, load, store, both = (a[k] for k in ARMS[:4])
        yield dict(case=case, bank_age=aperture(tuple(a.values())),
                   load={k: load[k] - alu[k] for k in METRICS},
                   store={k: store[k] - alu[k] for k in METRICS},
                   interaction={k: both[k] - load[k] - store[k] + alu[k] for k in METRICS},
                   dependency={k: a["dependent"][k] - both[k] for k in METRICS} if "dependent" in a else None)


def slopes(packet):
    cells = {(*key(r), r["arm"]): r for r in packet["rows"]}
    for route, spacing, phase, arm in product(ROUTES, ("adjacent", "gap"), range(6), ARMS):
        first = cells.get((route, f"single-{spacing}", phase, arm))
        repeat = cells.get((route, f"unrolled-{spacing}", phase, arm))
        if first and repeat:
            yield dict(case=(route, spacing, phase, arm), bank_age=aperture((first, repeat)),
                       delta={k: repeat[k] - first[k] for k in METRICS})


def entry_controls(packet):
    direct = {(*key(r)[1:], r["arm"]): r for r in packet["rows"] if r["route"] == "direct"}
    for r in packet["rows"]:
        case = (*key(r), r["arm"])
        peer = direct.get(case[1:])
        if r["route"] != "direct" and peer is not None:
            yield dict(case=case, bank_age=aperture((peer, r)),
                       delta={k: r[k] - peer[k] for k in METRICS})


def reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) != (2, 3) or forward["version"] != reverse["version"]:
        raise ValueError("Expected CDS1 forward and reverse packets")
    other = {r["cell"]: r for r in reverse["rows"]}
    for a in forward["rows"]:
        b = other.get(a["cell"])
        if b is not None:
            yield dict(cell=a["cell"], bank_age=aperture((a, b)), delta={k: b[k] - a[k] for k in METRICS})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet))
        packet["slopes"] = list(slopes(packet))
        packet["entry_controls"] = list(entry_controls(packet))
        if args.check:
            check(packet)
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            packet["reciprocal"] = list(reciprocal(packet, reverse))
            if args.check:
                check(reverse)
                if any(r["bank_age"] is None or any(r["delta"].values()) for r in packet["reciprocal"]):
                    raise ValueError("CDS1 reciprocal timing or BANK opening mismatch")
        print(json.dumps(packet, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
