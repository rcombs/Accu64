#!/usr/bin/env python3
"""Decode the #4008 PSR1 product forwarding and IMEM return fixture."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s29I")
ROW = Struct(">30I")
FORMS = (0, 6, 1, 7, 2, 4, 9, 16, 22, 32, 64, 128, 256, 512)
PREFIX_FORMS = (0, 9, 32, 512, 2048, 1024, 3072)
RETURN_REG, RETURN_LATE = 4096, 8192
LOAD_STORES = (0, 1024, 512, 3072)
LOAD_FORMS = tuple(mode | form for mode in (0, RETURN_REG, RETURN_LATE) for form in LOAD_STORES)
ORDERS = ((0x1A, 0x1B), (0x1C, 0x1D), (0x1E, 0x1F))
HI, LO, LINK, GUARD = 0x097B7918, 0x74001CBF, 0xA4001108, 0x647E2A51
RI = 0x007F3634
CONTRASTS = {
    "mfhi-mflo-store-dependence": ((0, 1), (6, -1)),
    "alu-store-dependence": ((1, 1), (7, -1)),
    "multiply-store-interaction": ((0, 1), (6, -1), (1, -1), (7, 1)),
    "hi-dependence": ((0, 1), (2, -1)),
    "lo-dependence": ((0, 1), (4, -1)),
    "store-free": ((1, 1), (9, -1)),
    "dynamic-return": ((0, 1), (16, -1)),
    "return-store-interaction": ((0, 1), (16, -1), (6, -1), (22, 1)),
    "return-gap": ((32, 1), (0, -1)),
    "reload-plus-one": ((64, 1), (0, -1)),
    "reload-plus-two": ((128, 1), (0, -1)),
    "delay-slot-store": ((512, 1), (256, -1)),
    "both-minus-register-sham": ((0, 1), (9, -1)),
    "gap-minus-register-sham": ((32, 1), (9, -1)),
    "delay-minus-register-sham": ((512, 1), (9, -1)),
    "multiply-sham-minus-register-sham": ((3072, 1), (9, -1)),
    "first-store-only-minus-multiply-sham": ((2048, 1), (3072, -1)),
    "last-store-only-minus-multiply-sham": ((1024, 1), (3072, -1)),
    "last-store-with-predecessor": ((0, 1), (2048, -1)),
    "two-store-interaction": ((0, 1), (2048, -1), (1024, -1), (3072, 1)),
}
for mode, name in ((RETURN_REG, "register-return"), (RETURN_LATE, "late-reload")):
    for form, label in zip(LOAD_STORES, ("both", "last-only", "delay-slot", "sham"), strict=True):
        CONTRASTS[f"{name}-{label}-minus-original"] = ((mode | form, 1), (form, -1))
        if form != 3072:
            CONTRASTS[f"{name}-{label}-store-cost"] = ((mode | form, 1), (mode | 3072, -1))
            CONTRASTS[f"{name}-{label}-store-cost-change"] = (
                (mode | form, 1), (mode | 3072, -1), (form, -1), (3072, 1))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4008, 0, "PSR1"):
            raise ValueError("Expected a completed #4008 PSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PSR1 header")
    magic, version, profile, stride, expected, count, flags, origin, elapsed, *setup = HEADER.unpack_from(data)
    prefix = profile in ORDERS[1]
    load = profile in ORDERS[2]
    forms = LOAD_FORMS if load else PREFIX_FORMS if prefix else FORMS if profile else FORMS[:4]
    lengths = (1, 2, 4) if load else (1, 2, 3, 4) if prefix else (1, 4) if profile else (1,)
    schedule = list(product(forms, lengths, range(6)))
    if profile in (0x1B, 0x1D, 0x1F):
        schedule.reverse()
    if (magic != b"PSR1" or version != 1 or profile not in (0, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F) or stride != ROW.size
            or expected != len(schedule) or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect PSR1 layout or selector")

    rows = []
    for key, word in zip(schedule[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True):
        if word[:3] != key:
            raise ValueError(f"Unexpected PSR1 key {word[:3]}")
        form, calls, phase, errors, clocks = word[:5]
        lower, upper, ri_open, ri_close, ri_stamp = word[5:10]
        stamps, values, data, fence = word[10:16], word[16:24], word[24:28], word[28:]
        index = ((stamps[2] - origin) & MASK) % 3
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        age = (stamps[2] - upper) & MASK
        bank_valid = (320 <= age <= 400 and ((ri_stamp - lower) & MASK) < 2400
                      and ri_open == ri_close == RI and ((upper - lower) & MASK) <= 128)
        rows.append(dict(form=form, calls=calls, phase=phase, clocks=clocks, flags=errors,
                         observed=2 * index + half, stamps=stamps, bank=(lower, upper),
                         age=age, ri=(ri_open, ri_close, ri_stamp), values=values, data=data, fence=fence,
                         valid=(bank_valid and 2 * index + half == phase and exact_cycles(stamps) == clocks
                                and values == (LO, HI, HI, LO, LINK, calls, 0, 1)
                                and data == (GUARD, HI, LO, GUARD ^ MASK) and fence == (GUARD, GUARD))))

    clocks = {(r["form"], r["calls"], r["phase"]): r["clocks"] for r in rows if r["valid"]}
    signed = []
    for calls, phase in product(lengths, range(6)):
        cuts = {}
        for name, factors in CONTRASTS.items():
            if all((form, calls, phase) in clocks for form, _ in factors):
                cuts[name] = sum(weight * clocks[form, calls, phase] for form, weight in factors)
        signed.append(dict(calls=calls, phase=phase, clocks=cuts))
    extra_calls = [
        dict(form=form, phase=phase, clocks=clocks[form, 4, phase] - clocks[form, 1, phase])
        for form, phase in product(forms, range(6))
        if (form, 4, phase) in clocks and (form, 1, phase) in clocks
    ]
    consecutive = [
        dict(form=form, calls=calls, phase=phase,
             clocks=clocks[form, calls, phase] - clocks[form, calls - 1, phase])
        for form, calls, phase in product(forms, lengths[1:], range(6))
        if (form, calls, phase) in clocks and (form, calls - 1, phase) in clocks
    ]
    intervals = [
        dict(form=form, first=first, last=last, phase=phase,
             clocks=clocks[form, last, phase] - clocks[form, first, phase])
        for form, (first, last), phase in product(forms, zip(lengths, lengths[1:]), range(6))
        if (form, last, phase) in clocks and (form, first, phase) in clocks
    ]
    runner, caller, leaf, output, h_sync, leap, restored = setup[:7]
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, runner=runner, caller=caller, leaf=leaf, output=output,
                h_sync=h_sync, leap=leap, restored=restored, before=setup[7:14], after=setup[14:],
                mailbox=mailbox, rows=rows, signed=signed, extra_calls=extra_calls, consecutive=consecutive,
                intervals=intervals)


def check(report):
    if (report["flags"] or report["count"] != report["expected"] or not report["restored"]
            or report["h_sync"] != 3093 or report["leap"] != 0x0C150C15
            or report["mailbox"] and not passing_result(report["mailbox"]["result"])):
        raise ValueError(f"PSR1 setup or verdict failed with flags {report['flags']:#x}")
    for row in report["rows"]:
        if not row["valid"] or row["flags"]:
            raise ValueError(f"PSR1 failed at form {row['form']:#x}, {row['calls']} calls, phase {row['phase']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--observe", action="store_true", help="Decode without requiring a passing verdict")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()

    reports = [decode(path.read_bytes()) for path in args.packet]
    if args.json:
        args.json.write_text(json.dumps(reports, indent=2) + "\n")
    for path, report in zip(args.packet, reports, strict=True):
        print(f"{path}: PSR1 {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
        for row in report["signed"]:
            print(f"  {row['calls']} calls, phase {row['phase']}: {row['clocks']}")
        if not args.observe:
            check(report)
    if len(reports) == 2 and not args.observe:
        if not any({r["profile"] for r in reports} == set(pair) for pair in ORDERS):
            raise ValueError("Expected one forward and one reverse scope")
        def outcomes(report):
            return {(r["form"], r["calls"], r["phase"]): r["clocks"] for r in report["rows"]}
        if outcomes(reports[0]) != outcomes(reports[1]):
            raise ValueError("Reciprocal PSR1 timing differs")


if __name__ == "__main__":
    main()
