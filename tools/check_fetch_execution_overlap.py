#!/usr/bin/env python3
"""Decode #2850 FXO1 and compare arithmetic cost across instruction sources."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s27I")
ROW = Struct(">4I2i30I2Q")
PROFILES = (2, 3)
SOURCES = ("warm", "cold", "uncached", "dmem", "imem")
OPS = ("nop", "multu", "mul.s", "mult", "dmultu", "divu", "add.s", "mtc0")
GROUPS = (("nop", 6),) + tuple((op, slot) for op in OPS[1:] for slot in (6, 7))
CASES = tuple((op, slot, source) for op, slot in GROUPS for source in SOURCES) + (
    ("multu", 31, "dmem"), ("multu", 31, "imem"),
)
TOTAL = len(CASES) * 6


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2850, 0, "FXO1"):
            raise ValueError("Expected a #2850 FXO1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated FXO1 header")
    (magic, version, profile, count, flags, origin, elapsed, pagemask, restored, runner,
     target, close, *devices) = HEADER.unpack_from(data)
    if (magic != b"FXO1" or version not in (1, 2) or profile not in PROFILES or count > TOTAL
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect FXO1 layout or selector")
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, errors, clocks, expected, extra, hidden = raw[:6]
        if cell != (TOTAL - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected FXO1 cell {cell} at row {i}")
        op, slot, source = CASES[cell // 6]
        phase = cell % 6
        anchor, first, last, ri, prime, ready, taglo, taghi = raw[6:14]
        before, after, stamps = raw[14:19], raw[19:24], raw[24:30]
        fp, fcsr, mask, marker, end, _, hi, lo = raw[30:]
        opening_half = ((stamps[1] - stamps[0]) & MASK) - 1
        closing_half = ((stamps[4] - stamps[3]) & MASK) - 1
        realized = 2 * (((stamps[2] - anchor) & MASK) % 3) + opening_half
        age = (stamps[2] - last) & MASK, (stamps[2] - first) & MASK
        end_age = (end - first) & MASK
        phase_ok = (realized == phase and exact_cycles(stamps) == clocks and origin == anchor
                    and 512 <= age[0] <= 640 and ((last - first) & MASK) <= 96
                    and ((end - stamps[5]) & MASK) < 2304 and end_age < 2304
                    and ri & 0x30000 == 0x30000 and not ((ri ^ devices[7]) & ~0x10000))
        rows.append(dict(cell=cell, op=op, slot=slot, source=source, phase=phase, realized=realized,
                         rcp_phase=realized % 3, opening_half=opening_half, closing_half=closing_half,
                         clocks=clocks, expected=expected, extra=extra, hidden=hidden, flags=errors,
                         phase_ok=bool(phase_ok), stamps=stamps, edge=(first, last), ages=age,
                         end=end, end_age=end_age, ri=ri, prime=prime, ready=ready, saved_tags=(taglo, taghi),
                         before=before, after=after, hi=hi, lo=lo, fp=fp, fcsr=fcsr, mask=mask, marker=marker))
    return dict(version=version, profile=profile, count=count, flags=flags, origin=origin,
                elapsed=elapsed, pagemask=pagemask, restored=restored, runner=runner, target=target,
                close=close, before=devices[:8], after=devices[8:], mailbox=mailbox, rows=rows,
                contrasts=contrasts(rows))


def contrasts(rows):
    timings = {(r["op"], r["slot"], r["source"], r["phase"]): r["clocks"] for r in rows if r["phase_ok"]}
    extra = {}
    for (op, slot, source, phase), total in timings.items():
        control = timings.get(("nop", 6, source, phase))
        if control is not None:
            extra[op, slot, source, phase] = total - control
    return [
        dict(op=op, slot=slot, source=source, phase=phase, extra=cost,
             warm_extra=extra.get((op, min(slot, 7), "warm", phase)))
        for (op, slot, source, phase), cost in sorted(extra.items())
    ]


def check(packet):
    if (packet["count"] != TOTAL or packet["flags"] or not packet["restored"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        bad = [(r["cell"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"FXO1 selector {packet['profile']} flags {packet['flags']:#x}, failing cells {bad[:8]}")
    baselines = {(r["source"], r["phase"]): r["clocks"] for r in packet["rows"] if r["op"] == "nop"}
    warm = {(r["op"], r["slot"], r["phase"]): r["clocks"] - baselines["warm", r["phase"]]
            for r in packet["rows"] if r["source"] == "warm"}
    if (packet["before"][:2] != packet["after"][:2]
            or (packet["before"][7] ^ packet["after"][7]) & ~0x10000
            or any(s[0] & 0xD != 1 or any(s[2:6]) or s[6] != 3093 or not s[7] & 0x20000
                   for s in (packet["before"], packet["after"]))):
        raise ValueError("FXO1 device state is outside the quiet fixture")
    integer = {
        "multu": (0x02139328, 0xFFFFFFFFB9E867AF),
        "mult": (0xFFFFFFFFFFDF3CAF, 0xFFFFFFFFB9E867AF),
        "dmultu": (0x0282174AA485E231, 0xB8CC56FFB9E867AF),
        "divu": (0x00DA73E2, 0x6D),
    }
    fp = {"mul.s": 0x40700000, "add.s": 0x40800000}
    different_mask = 0 if packet["pagemask"] == 0x6000 else 0x6000
    for r in packet["rows"]:
        op, slot, source, phase = (r[k] for k in ("op", "slot", "source", "phase"))
        hi, lo = integer.get(op, (0x1375, 0x6CE1))
        mask = different_mask if op == "mtc0" else packet["pagemask"]
        if (r["flags"] or not r["phase_ok"] or not r["ready"] or r["prime"] != 0x53495331
                or (r["hi"], r["lo"]) != (hi, lo) or r["fp"] != fp.get(op, 0x3F012345)
                or r["fcsr"] or r["mask"] != mask or r["marker"] != 0x5A11):
            raise ValueError(f"FXO1 cell {r['cell']} failed its fixture check")
        warm_cost = warm[op, min(slot, 7), phase]
        shift = warm_cost if source == "cold" and slot == 6 and op != "mtc0" else 0
        visible = r["clocks"] - baselines[source, (phase + shift) % 6]
        if packet["version"] == 2 and (r["clocks"] != r["expected"]
                                      or r["extra"] != r["clocks"] - baselines[source, phase]
                                      or r["hidden"] != warm_cost - visible):
            raise ValueError(f"FXO1 cell {r['cell']} failed its timing check")


def outcomes(packet):
    return {r["cell"]: tuple(r[k] for k in ("clocks", "hi", "lo", "fp", "fcsr", "mask", "marker"))
            for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                                or any(p["count"] != TOTAL for p in packets)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("Reciprocal FXO1 outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
