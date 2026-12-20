#!/usr/bin/env python3
"""Decode CPW1 and compare posted writes at matched cached and cartridge openings."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADERS = {1: Struct(">159I"), 2: Struct(">165I")}
ROW = Struct(">43I")
LENGTHS = (1, 5, 8)
ARMS = len(LENGTHS) * 8
METRICS = "entry issue ordered total caller adjacent".split()


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def decode(raw):
    full = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2471, 0, "CPW1"):
            raise ValueError("Expected the #2471 CPW1 mailbox")
        full = mailbox["parameter"]
    header = HEADERS.get(int.from_bytes(raw[4:8], "big"))
    if header is None or len(raw) < header.size:
        raise ValueError("Truncated or unsupported CPW1 header")
    h = header.unpack_from(raw)
    p = dict(zip("magic version stride expected complete flags elapsed full runner rom_offset rom_stride body_bytes age".split(), h))
    if (h[0] != 0x43505731 or h[2] != ROW.size or h[7] not in (0, 1)
            or (full is not None and full != h[7])):
        raise ValueError("Unexpected CPW1 layout")
    phases = tuple(range(6)) if h[7] else (0, 3)
    visits = ARMS * len(phases)
    if h[3] != visits * 2 or h[4] > h[3] or len(raw) != header.size + h[4] * ROW.size:
        raise ValueError("Invalid CPW1 packet size")
    p.update(cart_header=h[13:29], pi_timing=h[29:37], pi_after=h[37:45],
             video_saved=h[45:59], video_live=h[59:73], video_restored=h[73:87],
             device_before=h[87:99], device_after=h[99:111], sp_saved=h[111:135], sp_restored=h[135:159])
    if h[1] == 2:
        p.update(cart_identity=h[159:164], cart_timing_qualified=bool(h[164]))
    p["rows"] = []
    for i, r in enumerate(ROW.iter_unpack(raw[header.size:])):
        visit, cell = divmod(i, visits)
        if visit:
            cell = visits - cell - 1
        arm, phase = divmod(cell, len(phases))
        cart, arm_in_issuer = divmod(arm, ARMS // 2)
        bank, body = divmod(arm_in_issuer, len(LENGTHS) * 2)
        words, stores = LENGTHS[body // 2], body % 2
        offset = p["rom_offset"] + p["rom_stride"] * body
        if r[:6] != (visit, arm, words, stores, cart, bank) or r[7] != offset or r[14] != phases[phase]:
            raise ValueError(f"Unexpected CPW1 visit {i}")
        row = dict(zip("visit arm words stores cart imem flags rom_offset mi_before mi_after pi_before pi_after target pc phase".split(), r))
        c = r[21:29]
        row.update(ri=r[15:19], beam=r[19:21], count=c, value=r[29], marker=r[30], settled=r[31:43],
                   age=(delta(c[2], r[16]), delta(c[2], r[15])) if r[15] or r[16] else None,
                   entry=delta(c[3], c[2]), issue=delta(c[4], c[3]), ordered=delta(c[5], c[4]),
                   total=delta(c[5], c[3]), caller=delta(c[6], c[2]), adjacent=delta(c[7], c[5]))
        p["rows"].append(row)
    return p


def matched(*rows):
    return (all(r["age"] is not None and r["phase"] == rows[0]["phase"] and r["ri"][2] == rows[0]["ri"][2] for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def signed(a, b):
    return {metric: a[metric] - b[metric] for metric in METRICS}


def comparisons(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        groups[r["visit"], r["phase"], r["imem"]][r["cart"], r["words"], r["stores"]] = r
    result = {"store_minus_nop": [], "issuer_interaction": [], "nop_slope": []}
    for (visit, phase, imem), rows in groups.items():
        cohort = dict(visit=visit, phase=phase, imem=imem)
        for words in LENGTHS:
            for cart in (0, 1):
                keys = (cart, words, 1), (cart, words, 0)
                if all(k in rows for k in keys):
                    store, sham = (rows[k] for k in keys)
                    result["store_minus_nop"].append(dict(cohort, cart=cart, words=words,
                                                         matched=matched(store, sham), signed=signed(store, sham)))
            keys = (1, words, 1), (1, words, 0), (0, words, 1), (0, words, 0)
            if all(k in rows for k in keys):
                a, b, c, d = (rows[k] for k in keys)
                interaction = {k: (a[k]-b[k]) - (c[k]-d[k]) for k in METRICS}
                result["issuer_interaction"].append(dict(cohort, words=words, matched=matched(a,b,c,d), signed=interaction))
            if words == 1:
                continue
            for cart in (0, 1):
                keys = (cart, words, 0), (cart, 1, 0)
                if all(k in rows for k in keys):
                    long, short = (rows[k] for k in keys)
                    result["nop_slope"].append(dict(cohort, cart=cart, words=words,
                                                     matched=matched(long, short), signed=signed(long, short)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        packet = decode(path.read_bytes())
        pairs = comparisons(packet)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=packet, paired=pairs)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}",
              f"ROM +{packet['rom_offset']:#x}, PI timing {packet['pi_timing']}")
        for kind, rows in pairs.items():
            cohorts = defaultdict(list)
            for r in rows:
                cohorts[r.get("cart"), r["imem"], r["words"]].append(r)
            for condition, arms in sorted(cohorts.items()):
                values = {k: [min(r["signed"][k] for r in arms), max(r["signed"][k] for r in arms)] for k in METRICS}
                print(kind, condition, f"{sum(r['matched'] for r in arms)}/{len(arms)} matched", values)


if __name__ == "__main__":
    main()
