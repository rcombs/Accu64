#!/usr/bin/env python3
"""Decode the #4147 PCP1 branch-slot store and IMEM return scope."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_product_store_return import GUARD, HEADER, HI, LO, RI, decode as decode_psr
from scope_mailbox import decode as decode_mailbox

TEST = 4147
ROW = Struct(">34I")
FORMS = (7168, 5120, 4096)
PATHS = ("gap-0", "gap-1", "gap-2", "straight")
LINK = 0xA400111C
PREFIX_SEED = 0x3958BE74


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "PCP1"):
            raise ValueError("Expected a completed #4147 PCP1 mailbox")
    magic, version, profile, stride, expected, count, flags, origin, elapsed, *setup = HEADER.unpack_from(data)
    lengths = (1, 2, 4) if profile else (1, 4)
    schedule = list(product(range(len(PATHS)), range(2), FORMS, lengths, range(6)))
    if profile == 2:
        schedule.reverse()
    if (magic != b"PCP1" or version != 1 or profile not in (0, 1, 2) or stride != ROW.size
            or expected != len(schedule) or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect PCP1 layout or selector")
    rows = []
    for key, word in zip(schedule[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True):
        form, calls, phase, errors, clocks = word[:5]
        lower, upper, ri_open, ri_close, ri_stamp = word[5:10]
        stamps, values, backing, fence = word[10:16], word[16:24], word[24:28], word[28:30]
        path, store, prefix, guard = word[30:]
        if (path, store, form, calls, phase) != key:
            raise ValueError(f"Unexpected PCP1 key {key}")
        index = ((stamps[2] - origin) & MASK) % 3
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        age = (stamps[2] - upper) & MASK
        bank_valid = (96 <= age <= 176 and ((ri_stamp - lower) & MASK) < 2400
                      and ri_open == ri_close == RI and ((upper - lower) & MASK) <= 128)
        valid = (bank_valid and 2 * index + half == phase and exact_cycles(stamps) == clocks
                 and values == (LO, HI, HI, LO, LINK, calls, 0, 1)
                 and backing == (GUARD, HI, LO, GUARD ^ MASK) and fence == (GUARD, GUARD)
                 and prefix == (HI if store else PREFIX_SEED) and guard == GUARD)
        extra = min(path + 3, 5)
        stores = store + FORMS.index(form)
        reference = 65 - phase % 3 + calls * (840 + 30 * extra + 9 * stores)
        rows.append(dict(path=PATHS[path], store=store, form=form, calls=calls, phase=phase,
                         clocks=clocks, reference=reference, flags=errors, observed=2 * index + half,
                         stamps=stamps, bank=(lower, upper), age=age, ri=(ri_open, ri_close, ri_stamp),
                         values=values, backing=backing, fence=fence, prefix=prefix, guard=guard, valid=valid))
    runner, caller, leaf, backing, h_sync, leap, restored = setup[:7]
    return dict(profile=profile, expected=expected, count=count, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, caller=caller, leaf=leaf, backing=backing, h_sync=h_sync, leap=leap,
                restored=restored, before=setup[7:14], after=setup[14:], mailbox=mailbox, rows=rows)


def signed(report, legacy=None):
    clocks = {(r["path"], r["store"], r["form"], r["calls"], r["phase"]): r["clocks"]
              for r in report["rows"] if r["valid"]}
    old = {(r["form"], r["calls"], r["phase"]): r["clocks"]
           for r in legacy["rows"] if r["valid"]} if legacy else {}
    for (path, store, form, calls, phase), actual in clocks.items():
        sham = clocks.get((path, 0, form, calls, phase))
        leaf_sham = clocks.get((path, store, FORMS[0], calls, phase))
        no_store = clocks.get((path, 0, FORMS[0], calls, phase))
        prior = old.get((form, calls, phase))
        control = old.get((FORMS[0], calls, phase))
        straight = clocks.get(("straight", store, form, calls, phase))
        deltas = {}
        if sham is not None:
            deltas["prefix"] = actual - sham
        if leaf_sham is not None:
            deltas["leaf"] = actual - leaf_sham
        if None not in (sham, leaf_sham, no_store):
            deltas["interaction"] = actual - sham - leaf_sham + no_store
        if prior is not None and control is not None and leaf_sham is not None:
            deltas["over-psr1"] = actual - prior
            deltas["leaf-over-psr1"] = actual - leaf_sham - (prior - control)
        if path == "gap-2" and straight is not None:
            deltas["over-straight"] = actual - straight
        yield dict(path=path, store=store, form=form, calls=calls, phase=phase, deltas=deltas)


def check(report):
    if (report["flags"] or report["count"] != report["expected"] or not report["restored"]
            or report["h_sync"] != 3093 or report["leap"] != 0x0C150C15
            or report["mailbox"] and not passing_result(report["mailbox"]["result"])):
        raise ValueError("PCP1 failed its ROM verdict or device setup checks")
    for row in report["rows"]:
        if row["flags"] or not row["valid"] or row["clocks"] != row["reference"]:
            raise ValueError(f"Invalid PCP1 row: {row}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--legacy", type=Path, help="matched #4008 /1e or /1f raw packet")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    if args.check:
        check(report)
    old = decode_psr(args.legacy.read_bytes()) if args.legacy else None
    report["signed"] = list(signed(report, old))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
