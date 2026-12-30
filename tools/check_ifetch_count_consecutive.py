#!/usr/bin/env python3
"""Decode #1457 CCR1 independent Count returns from halted SP memory."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s19I")
ROW = Struct(">26I")
FORWARD, REVERSE = 0x152, 0x153
LEGACY_FORWARD, LEGACY_REVERSE = 0x148, 0x149
GAPS = (0, 1, 2, 8)
OPERATIONS = ("nop", "count", "compare")
CASES = 58
EXPECTED = 2 * 3 * CASES * 6


def plan(index):
    if index < 48:
        return dict(operation=OPERATIONS[index % 2], gap=GAPS[index // 4 % 4], prior=index // 16,
                    middle=not bool(index & 2), third=True, age=0)
    if index == 48:
        return dict(operation="compare", gap=0, prior=1, middle=True, third=True, age=0)
    if index < 55:
        return dict(operation=OPERATIONS[(index - 49) % 2], gap=(index - 49) // 2, prior=1,
                    middle=True, third=False, age=0)
    return dict(operation=OPERATIONS[index - 55], gap=0, prior=1, middle=True, third=True, age=1)


def elapsed(count, epoch):
    return (count - epoch) & 0xffffffff


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated CCR1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, flags, stride = h[:6]
    if (magic != b"CCR1" or version != 1 or profile not in (FORWARD, REVERSE, LEGACY_FORWARD, LEGACY_REVERSE)
            or stride != ROW.size or count > EXPECTED or len(data) != HEADER.size + count * stride):
        raise ValueError("Invalid CCR1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1457, profile, "CCR1"):
        raise ValueError("Expected the matching #1457 CCR1 mailbox")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pc, case, phase, origin, bad = w[:5]
        slot = EXPECTED - 1 - i if profile in (REVERSE, LEGACY_REVERSE) else i
        expected_pc = 0xa4000800 + (slot // (6 * CASES * 3)) * 0x1000 + (0, 12, 28)[slot // (6 * CASES) % 3]
        if (pc, case, phase) != (expected_pc, slot // 6 % CASES, slot % 6):
            raise ValueError(f"Unexpected CCR1 visitor {i}")
        opening, closing, edge, ri = w[5:8], w[8:11], w[11:13], w[13:15]
        prior2, prime, later, second, first, prior1, vi, done, third, compare, cause = w[15:]
        spec = plan(case)
        open_half, close_half = elapsed(opening[1], opening[0]) - 1, elapsed(closing[1], closing[0]) - 1
        if not bad and (open_half not in (0, 1) or close_half not in (0, 1)
                        or 2 * (elapsed(opening[2], origin) % 3) + open_half != phase):
            raise ValueError(f"Invalid CCR1 phase at visitor {i}")
        epoch = 0 if spec["operation"] == "count" else opening[2]
        samples = [first, second if spec["middle"] else None, third if spec["third"] else None, later]
        rows.append(dict(case=case, pc=pc, phase=phase, origin=origin, flags=bad, done=done,
                         **spec, open=opening, close=closing, halves=(open_half, close_half), edge=edge, ri=ri,
                         bank_age=[elapsed(opening[2], edge[1]), elapsed(opening[2], edge[0])],
                         prior_values=(prior1, prior2), prior_offsets=[elapsed(x, opening[2]) for x in (
                             [prior1, prior2] if spec["prior"] == 2 else [prior1] if spec["prior"] else [])],
                         samples=samples, returns=[elapsed(x, epoch) if x is not None else None for x in samples],
                         close_clocks=2 * elapsed(closing[0], epoch) + close_half -
                         (0 if spec["operation"] == "count" else open_half),
                         compare=compare, cause=cause, prime=prime, vi=vi,
                         raw_middle=second, raw_third=third))
    return dict(profile=profile, count=count, flags=flags, ages=h[6:8], original=h[8:11], restored=h[11:14],
                sp=h[14:16], horizontal=h[16:18], boot=h[18:20], mailbox=mailbox, rows=rows)


def pairs(packet):
    rows = {(r["pc"], r["phase"], r["case"]): r for r in packet["rows"] if not r["flags"]}
    for key, held in rows.items():
        if held["third"] or held["prior"] != 1:
            continue
        reference = rows.get((*key[:2], 16 + held["gap"] * 4 + (held["operation"] == "count")))
        if not reference:
            continue
        overlap = (max(held["bank_age"][0], reference["bank_age"][0]) <=
                   min(held["bank_age"][1], reference["bank_age"][1]))
        yield dict(pc=held["pc"], phase=held["phase"], operation=held["operation"], gap=held["gap"],
                   bank_match=overlap, third_read_close_delta=reference["close_clocks"] - held["close_clocks"],
                   third_read_late_delta=reference["returns"][-1] - held["returns"][-1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest verdict")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        from check_pi_read_admission import passing_result
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"]) or
                (mb and (mb["status"] or not passing_result(mb["result"])))):
            raise ValueError(f"CCR1 failed with flags {packet['flags']:#x}")
    packet["third_read_pairs"] = list(pairs(packet))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
