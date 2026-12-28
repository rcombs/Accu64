#!/usr/bin/env python3
"""Decode #4005 RCR1 strobe-free read classes and matched slot contrasts."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s25I")
ROW = Struct(">38I")
PORTS = dict(mi_version=0xa4300004, vi_control=0xa4400000, vi_width=0xa4400008,
             vi_current=0xa4400010, ai_len=0xa4500004, ai_status=0xa450000c,
             sp_pc=0xa4080000, semaphore_clear=0xa404001c, semaphore_held=0xa404001c,
             pi_status=0xa4600010)
FORMS = ("sham", "first", "first_use", "second", "second_use")
PRIMER = 0x68abf321
BANK = 0x10000
ENABLE = 0x20000
AI_PHASE = 0x0009ffff
FIXED = dict(vi_control=0, vi_width=320, ai_len=0, sp_pc=0x2a8)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4005, "RCR1"):
            raise ValueError("Expected a #4005 RCR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RCR1 header")
    (magic, version, profile, complete, expected, flags, stride, origin, entry, site,
     busy0, busy1, ri0, ri1, tag0, tag1, *extra) = HEADER.unpack_from(data)
    phases = (0, 3) if profile == 9 else tuple(range(6))
    plan = list(product(PORTS, FORMS, phases))
    if (magic != b"RCR1" or version != 1 or profile not in (7, 8, 9) or len(data) != HEADER.size + complete * ROW.size
            or stride != ROW.size or expected != len(plan) or complete > expected
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid RCR1 layout or selector")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, port_index, form_index, phase, errors, clocks = w[:6]
        if cell != (i if profile != 8 else expected - 1 - i):
            raise ValueError(f"Unexpected RCR1 visit {i}")
        port, form, scheduled = plan[cell]
        if port != tuple(PORTS)[port_index] or form != FORMS[form_index] or phase != scheduled:
            raise ValueError(f"Unexpected RCR1 arm or phase at visit {i}")
        stamps, edge = w[24:30], w[8:10]
        rows.append(dict(cell=cell, port=port, form=form, phase=phase, flags=errors, clocks=clocks,
                         ri=w[6:8], edge=edge, pause=w[10:12], mi=w[12:14], sp=w[14:16],
                         before=w[16], after=w[17], clear=w[18], address=w[19], origin=w[20],
                         expected=w[21], stale=w[23], stamps=stamps, value=w[30], used=w[31],
                         prime=w[32], path=w[33], tags=w[34:38],
                         bank_age=(relative(stamps[2], edge[1]), relative(stamps[2], edge[0])),
                         load_slot_phase=(phase + 1 + form.startswith("second")) % 6 if form != "sham" else None))
    return dict(version=version, profile=profile, complete=complete, expected=expected, flags=flags,
                origin=origin, entry=entry, site=site, busy=(busy0, busy1), ri=(ri0, ri1), saved_tags=(tag0, tag1),
                video=tuple(extra[:4]), saved_pc=extra[4], restored_pc=extra[5], saved_sem=extra[6],
                restored_sem=extra[7], owned=extra[8], elapsed=extra[9], phases=phases, mailbox=mailbox, rows=rows)


def check(packet):
    ri0, ri1 = packet["ri"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["mailbox"])
            or any(packet["busy"]) or not packet["owned"] or not ri0 & ENABLE or (ri0 ^ ri1) & ~BANK
            or packet["video"] != (0, 320, 0, 0x03ff0000) or (packet["entry"], packet["site"]) != (0x80286000, 0x802861c0)
            or packet["saved_pc"] != packet["restored_pc"] or packet["saved_sem"] != packet["restored_sem"]):
        raise ValueError(f"RCR1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        port, form, phase = r["port"], r["form"], r["phase"]
        sham, held = form == "sham", port == "semaphore_held"
        sem = port.startswith("semaphore")
        mask = ~AI_PHASE if port == "ai_status" else 0xffffffff
        value = r["stale"] if sham else r["expected"]
        wanted_tag = (packet["site"] & 0x1ffff000) >> 4 | 0x80
        pause0, pause1 = r["pause"]
        span = relative(pause1, pause0)
        if (r["flags"] or r["origin"] != packet["origin"] or r["address"] != PORTS[port]
                or r["clocks"] != cycles(r["stamps"]) or phase != launch_phase(r["stamps"], packet["origin"])
                or r["ri"][0] != r["ri"][1] or r["ri"][0] & ENABLE
                or r["mi"][0] != r["mi"][1] or r["sp"][0] != r["sp"][1] or r["sp"][0] & 13 != 1
                or r["tags"][:2] != r["tags"][2:] or any(tag & 0x0fffffc0 != wanted_tag for tag in r["tags"])
                or not 0 <= relative(r["stamps"][0], pause0) < relative(r["stamps"][5], pause0) < span < 4688
                or not 0 <= relative(pause0, r["edge"][1]) < 4688
                or not 0 <= relative(r["edge"][1], r["edge"][0]) < 160
                or (r["value"] ^ value) & (0xffffffff if sham else mask)
                or r["used"] != (r["value"] >> 16 if form.endswith("_use") else 0)
                or r["path"] != 1 or r["prime"] != PRIMER
                or (sem and (r["before"] or r["clear"] or r["expected"] != held or r["after"] != (held or not sham)))
                or (not sem and (r["expected"] != r["before"] or (r["before"] ^ r["after"]) & mask))
                or r["before"] != FIXED.get(port, r["before"])
                or (port == "ai_status" and r["before"] & 0xc0000000) or (port == "pi_status" and r["before"] & 3)):
            raise ValueError(f"RCR1 row {r['cell']} failed")


def contrasts(packet):
    index = {(r["port"], r["form"], r["phase"]): r for r in packet["rows"]}
    for port, phase in product(PORTS, packet["phases"]):
        rows = [index.get((port, form, phase)) for form in FORMS]
        if any(r is None for r in rows):
            continue
        a, b, c, d, e = (r["clocks"] for r in rows)
        yield dict(port=port, phase=phase, clocks=dict(zip(FORMS, (a, b, c, d, e))),
                   first=b - a, second=d - a, first_use=c - b, second_use=e - d, second_minus_first=d - b,
                   bank_ages={r["form"]: r["bank_age"] for r in rows})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Export raw rows even on a failing timing verdict")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if not args.raw:
        check(packet)
    packet["contrasts"] = list(contrasts(packet))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
