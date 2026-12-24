#!/usr/bin/env python3
"""Decode VFE1's first VI activation, sequential refill and witnesses."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


MAGIC, TEST = 0x56464531, 2414
HEADER, ROW, WITNESS = Struct(">60I"), Struct(">35I"), Struct(">50I")
BASE_PADS = (*range(0, 149, 4), 192)
EXTRA_PADS = (21, 22, 23, 54, 101, 102, 103, 105, 106, 107)
SETUPS = tuple(product(range(2), repeat=3))
FIELD_NAMES = """
magic version profile count flags stride origin elapsed code h_store store demand prime scan
witness_count witness_stride
""".split()
TRACE_FIELDS = """
origin cold bank_age tag_before tag_after ri_lo ri_hi ri_word h_stamp pre0 pre1 pre2
open0 open1 open2 close0 close1 close2 prime value complete
""".split()
DEVICES = """
vi origin width current h_start v_start h_sync x_scale y_scale ai_control ai_len ai_status sp
sp_full sp_busy dp mi pi si refresh
""".split()
ROW_FIELDS = """
visit fresh late_bank enable pad flags beam_before beam_after ri_after control h_total
issue_phase demand_age cycles
""".split()


def delta(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def interval(a, b, lo, hi):
    return [delta(a, hi), delta(b, lo)]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    at = HEADER.size + len(SETUPS) * 2 * WITNESS.size
    if len(data) < at:
        raise ValueError("truncated VFE1 header")
    words = HEADER.unpack_from(data)
    p = dict(zip(FIELD_NAMES, words[:16], strict=True))
    if ((p["magic"], p["stride"], p["witness_stride"]) != (MAGIC, ROW.size, WITNESS.size)
            or p["version"] not in (1, 2)):
        raise ValueError("incorrect VFE1 wire layout")
    if (p["profile"] not in (19, 20)
            or (mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST, p["profile"], 0))):
        raise ValueError("incorrect VFE1 selection")
    groups = [(v, *s) for v in ((0, 1) if p["profile"] == 19 else (1, 0))
              for s in (SETUPS if v == 0 else reversed(SETUPS))]
    cells = tuple(product(BASE_PADS if p["version"] == 1 else EXTRA_PADS + BASE_PADS, range(2)))
    plan = [(g, c) for g in groups for c in (cells if g[0] == 0 else reversed(cells))]
    if (p["count"] > len(plan) or p["witness_count"] > len(groups) or len(data) != at + p["count"] * ROW.size):
        raise ValueError("incorrect VFE1 packet size")
    p.update(mailbox=mailbox, grade=words[16:20], start=dict(zip(DEVICES, words[20:40], strict=True)),
             end=dict(zip(DEVICES, words[40:60], strict=True)), witnesses=[], rows=[])
    for i in range(p["witness_count"]):
        w = WITNESS.unpack_from(data, HEADER.size + i * WITNESS.size)
        if w[:4] != groups[i]:
            raise ValueError(f"incorrect VFE1 witness order at {i}")
        trace = dict(zip(TRACE_FIELDS, w[5:26], strict=True))
        points = [dict(zip(("lo", "current", "ri", "hi"), w[j:j + 4], strict=True))
                  for j in range(26, 50, 4)]
        first, before_a, before_b, after_a, after_b, last = points
        edges = [dict(before=b, after=a, from_pre_store=interval(b["lo"], a["hi"], trace["pre2"], trace["pre2"]))
                 for b, a in ((before_a, after_a), (before_b, after_b)) if a["hi"]]
        p["witnesses"].append(dict(group=groups[i], flags=w[4], trace=trace, first=first, edges=edges, last=last))
    for i, w in enumerate(ROW.iter_unpack(data[at:])):
        r = dict(zip(ROW_FIELDS, w[:14], strict=True))
        t = dict(zip(TRACE_FIELDS, w[14:], strict=True))
        if (w[:4], (r["pad"], t["cold"])) != plan[i]:
            raise ValueError(f"incorrect VFE1 row order at {i}")
        r.update(index=i, trace=t, bank_opening=interval(t["pre2"], t["pre2"], t["ri_lo"], t["ri_hi"]),
                 bank_polarity_after=(r["ri_after"] >> 16) & 1)
        p["rows"].append(r)
    return p


def contrasts(packet):
    cells = {}
    for r in packet["rows"]:
        if not r["flags"] and r["trace"]["complete"]:
            key = tuple(r[k] for k in ("visit", "fresh", "late_bank", "pad"))
            cells.setdefault(key, {})[r["enable"], r["trace"]["cold"]] = r
    for key, group in cells.items():
        if len(group) != 4:
            continue
        off_hot, off_cold, on_hot, on_cold = [group[t] for t in product(range(2), repeat=2)]
        rows = [off_hot, off_cold, on_hot, on_cold]
        age = [r["demand_age"] for r in rows]
        phase = [r["issue_phase"] for r in rows]
        bank = [max(r["bank_opening"][0] for r in rows), min(r["bank_opening"][1] for r in rows)]
        off = off_cold["cycles"] - off_hot["cycles"]
        on = on_cold["cycles"] - on_hot["cycles"]
        yield dict(visit=key[0], fresh=key[1], late_bank=key[2], pad=key[3], age=age, phase=phase,
                   rows=[r["index"] for r in rows], bank_overlap=bank if bank[0] <= bank[1] else None,
                   matched=len(set(age)) == 1 and len(set(phase)) == 1 and bank[0] <= bank[1],
                   stopped=off, enabled=on, enabled_minus_stopped=on - off)


def check(packet):
    expected = len(SETUPS) * 2
    grade = packet["grade"]
    pads = len(BASE_PADS) + (len(EXTRA_PADS) if packet["version"] == 2 else 0)
    if (packet["flags"] or packet["count"] != expected * pads * 2 or packet["witness_count"] != expected
            or any(r["flags"] for r in packet["rows"]) or any(w["flags"] for w in packet["witnesses"])
            or grade[0] != 8 or not grade[2] <= grade[1] <= grade[3]):
        raise ValueError(f"VFE1 flags {packet['flags']:#x}, verdict {grade}, rows {packet['count']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet))
        print(json.dumps(packet))
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
