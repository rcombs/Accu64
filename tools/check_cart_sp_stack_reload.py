#!/usr/bin/env python3
"""Decode #4055 CSJ1 load, local-store and redirect windows."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s78I")
ROW = Struct(">47I")
DMEM = 0xa4000f6c
IMEM = 0xa4001f6c
SP_TARGET = 0xa4000140
VIRTUAL = 0x04000000
PAGE = 4096
KEYS = ("clocks", "entry_count", "prefix_count", "redirect_count", "return_count")
DOM1 = (0x40, 0x12, 7, 3)


def describe(arm):
    if arm >= 24:
        special = arm - 24
        tail = special < 2
        return dict(kind="tail" if tail else "use", variant=6 + special, source=DMEM,
                    loads=4 * special if tail else 1, stores=4 if tail else 0,
                    to_sp=True, direct=tail, target_word=True, dependent=bool(special & 1))
    load = arm % 3
    store = arm // 3 % 2
    return dict(kind="main", variant=3 * store + load, source=IMEM if arm // 6 % 2 else DMEM,
                loads=4 if load == 2 else load, stores=store, to_sp=arm >= 12,
                direct=False, target_word=False, dependent=False)


def seed(site, i):
    return 0x5d28a361 ^ (site * 0x1020201) ^ (i * 0x319)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4055, "CSJ1"):
            raise ValueError("Expected a #4055 CSJ1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CSJ1 header")
    (magic, version, profile, expected, complete, flags, stride, origin, rom, bias, alias,
     qualified, mapped, pi_set, *extra) = HEADER.unpack_from(data)
    phases = (0, 3) if profile == 6 else tuple(range(6))
    plan = list(product(range(28), phases))
    if (magic != b"CSJ1" or version != 1 or profile not in (4, 5, 6)
            or len(data) != HEADER.size + complete * ROW.size or stride != ROW.size
            or expected != len(plan) or complete > expected or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid CSJ1 layout or selector")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, errors, clocks = w[:3]
        if cell != (i if profile != 5 else expected - 1 - i):
            raise ValueError(f"Unexpected CSJ1 visit {i}")
        arm, phase = plan[cell]
        stamps, taps, edge, ri = w[28:34], w[34:37], w[37:39], w[39:41]
        rows.append(dict(cell=cell, arm=arm, phase=phase, flags=errors, clocks=clocks, **describe(arm),
                         beam=w[3:5], mi=w[5:7], pi=w[7:9], sp=w[9:11], settled=w[11:19],
                         entry=w[19], target=w[20], source_addr=w[21], origin=w[22], phase_input=w[23],
                         expected=w[24:28], stamps=stamps, taps=taps, edge=edge, ri=ri, after=w[41],
                         reads=w[42:46], marker=w[46],
                         bank_age=(relative(stamps[2], edge[1]), relative(stamps[2], edge[0])),
                         end_age=relative(w[41], edge[0]), entry_count=relative(taps[0], stamps[2]),
                         prefix_count=relative(taps[1], taps[0]), redirect_count=relative(taps[2], taps[1]),
                         return_count=relative(stamps[3], taps[2])))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                rom=rom, bias=bias, alias=alias, origin=origin, qualified=qualified, mapped=mapped, pi_set=pi_set,
                video=tuple(extra[:4]), identity=tuple(extra[4:9]),
                timing=tuple(tuple(extra[k:k + 8]) for k in (9, 17, 25)),
                saved_words=tuple(extra[33:]), mailbox=mailbox, phases=phases, rows=rows)


def aperture(rows):
    lo = max(r["bank_age"][0] for r in rows)
    hi = min(r["bank_age"][1] for r in rows)
    return (lo, hi) if lo <= hi and len({r["ri"] for r in rows}) == 1 else None


def check(packet):
    saved, live, restored = packet["timing"]
    sig, _, _, fw, revision = packet["identity"]
    rom, alias = packet["rom"], packet["alias"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["mailbox"])
            or packet["video"] != (0, 3093, 0, 0x03ff0000) or not (packet["mapped"] and packet["pi_set"])
            or saved != restored or live[:4] != DOM1 or live[4:] != saved[4:]
            or packet["qualified"] != ((sig, fw, revision) == (0x53437632, 0x00020014, 2))
            or rom % 512 or not 0x10000000 <= rom < 0x14000000 or alias != VIRTUAL + rom % PAGE
            or packet["bias"] % 80 or not 0 <= packet["bias"] < 80 * 32):
        raise ValueError(f"CSJ1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        entry = rom + r["variant"] * PAGE + 0xa0000000 if r["direct"] else alias
        target = SP_TARGET if r["to_sp"] else entry + 64
        expected = tuple(SP_TARGET if r["target_word"] and i == 5 else seed(0, i) for i in (5, 4, 3, 2))
        settled = tuple(expected[1] if 6 - r["stores"] <= i < 6 else seed(2, i) for i in range(8))
        if (r["flags"] or r["origin"] != packet["origin"] or r["phase_input"] != r["phase"]
                or (r["entry"], r["target"], r["source_addr"]) != (entry, target, r["source"])
                or r["expected"] != expected or r["reads"] != expected or r["settled"] != settled
                or r["marker"] != 0x7923 or r["pi"][0] != r["pi"][1] or r["pi"][0] & 15
                or r["mi"][0] != r["mi"][1] or r["sp"][0] != r["sp"][1] or r["sp"][0] & 13 != 1
                or r["ri"][0] != r["ri"][1] or r["ri"][0] & 0x30000 != 0x30000
                or not 512 <= r["bank_age"][0] <= 640 or r["bank_age"][1] - r["bank_age"][0] > 128
                or not 0 <= r["end_age"] < 2910 or r["clocks"] != cycles(r["stamps"])
                or r["phase"] != launch_phase(r["stamps"], packet["origin"])):
            raise ValueError(f"CSJ1 row {r['cell']} failed")
    for phase in packet["phases"]:
        if aperture([r for r in packet["rows"] if r["phase"] == phase]) is None:
            raise ValueError(f"CSJ1 phase {phase} has no common BANK aperture")


def signed(active, control):
    paired = aperture((active, control))
    return dict(bank_age=paired, clocks=active["clocks"] - control["clocks"],
                count={key: active[key] - control[key] for key in KEYS[1:]})


def contrasts(packet):
    rows = {(r["arm"], r["phase"]): r for r in packet["rows"]}
    for phase in packet["phases"]:
        def pair(active, control):
            a, b = rows.get((active, phase)), rows.get((control, phase))
            return None if a is None or b is None else signed(a, b)

        for to_sp, source, store in product((False, True), (DMEM, IMEM), (0, 1)):
            first = 12 * to_sp + 6 * (source == IMEM) + 3 * store
            yield dict(phase=phase, to_sp=to_sp, source=source, stores=store,
                       one_minus_sham=pair(first + 1, first), four_minus_sham=pair(first + 2, first),
                       four_minus_one=pair(first + 2, first + 1))
        for source, store, load_form in product((DMEM, IMEM), (0, 1), range(3)):
            first = 6 * (source == IMEM) + 3 * store + load_form
            yield dict(phase=phase, source=source, stores=store, loads=(0, 1, 4)[load_form],
                       sp_minus_cart=pair(first + 12, first))
        for to_sp, source, load_form in product((False, True), (DMEM, IMEM), range(3)):
            first = 12 * to_sp + 6 * (source == IMEM) + load_form
            yield dict(phase=phase, to_sp=to_sp, source=source, loads=(0, 1, 4)[load_form],
                       preceding_store_minus_sham=pair(first + 3, first))
        yield dict(phase=phase, boot_tail=pair(25, 24), immediate_use=pair(27, 26))


def reciprocal(forward, reverse):
    right = {(r["arm"], r["phase"]): r for r in reverse["rows"]}
    for row in forward["rows"]:
        other = right.get((row["arm"], row["phase"]))
        if other is not None:
            yield dict(arm=row["arm"], phase=row["phase"], **signed(other, row))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--raw", action="store_true", help="Export measurements even on an unsuccessful verdict")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if not args.raw:
        check(p)
    p["contrasts"] = list(contrasts(p))
    if args.reverse:
        rev = decode(args.reverse.read_bytes())
        if not args.raw:
            check(rev)
        p["reciprocal"] = list(reciprocal(p, rev))
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
