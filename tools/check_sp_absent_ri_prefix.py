#!/usr/bin/env python3
"""Decode #1494 RIP1 mapped-read store-place and consumer prefixes."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s85I")
ROW = Struct(">27I")
MAIN_CUTS = (0, 1, 2, 3, 4, 5, 7)
USE_CUTS = (2, 3, 4, 5, 6, 7, 9)
LEADS = ("sham", "dmem", "same_word", "other_half", "other_beat")
TAILS = ("sham", "dmem_first", "dmem_both", "ram_first", "ram_both")
CONSUMERS = ("independent", "immediate", "one_intervening", "two_intervening")
MAIN_ROWS = len(MAIN_CUTS) * 6 * len(LEADS) * len(TAILS)
EXPECTED = MAIN_ROWS + len(USE_CUTS) * 6 * 3 * len(CONSUMERS)


def delta(n, base):
    return (n - base) & 0xffffffff


def case(cell):
    if cell < MAIN_ROWS:
        cell, tail = divmod(cell, len(TAILS))
        cell, lead = divmod(cell, len(LEADS))
        cell, phase = divmod(cell, 6)
        return "placement", MAIN_CUTS[cell], phase, LEADS[lead], TAILS[tail], CONSUMERS[0]
    cell, consumer = divmod(cell - MAIN_ROWS, len(CONSUMERS))
    cell, lead = divmod(cell, 3)
    cell, phase = divmod(cell, 6)
    return "consumer", USE_CUTS[cell], phase, LEADS[lead], TAILS[-1], CONSUMERS[consumer]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated RIP1 header")
    h = HEADER.unpack_from(data)
    magic, version, flags, expected, complete, ram, revision, size, _, profile = h[:10]
    if (magic != b"RIP1" or version != 1 or profile not in (15, 16) or expected != EXPECTED
            or complete > expected or len(data) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid RIP1 packet size or selection")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1494, profile, "RIP1"):
        raise ValueError("RIP1 mailbox selection mismatch")
    origin = h[82]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, bad = w[:2]
        if cell != (i if profile == 15 else EXPECTED - 1 - i):
            raise ValueError(f"Unexpected RIP1 visit {i}")
        grid, cut, phase, lead, tail, consumer = case(cell)
        bank, stamps, body = w[2:5], w[5:11], w[11:13]
        ordered, load, returned, readback, alu, prime, late = w[13:20]
        half = delta(stamps[1], stamps[0]) - 1
        end_half = delta(stamps[4], stamps[3]) - 1
        if not bad and (half not in (0, 1) or end_half not in (0, 1)
                        or (2 * (delta(stamps[0], origin) % 3) + half) % 6 != phase):
            raise ValueError(f"Invalid RIP1 opening {i}")
        rows.append(dict(cell=cell, flags=bad, grid=grid, cut=cut, phase=phase,
                         lead=lead, tail=tail, consumer=consumer, bank=bank, stamps=stamps, body=body,
                         ordered=ordered, load=load, returned=returned, readback=readback, alu=alu,
                         prime=prime, late=late, dmem=w[20:23], mapped=w[23:26], refresh=w[26],
                         halves=(half, end_half), age=(delta(stamps[0], bank[1]), delta(stamps[0], bank[0])),
                         clocks=2 * delta(stamps[3], stamps[0]) + end_half - half,
                         body_from_open=tuple(delta(t, stamps[0]) for t in body),
                         ordered_from_open=delta(ordered, stamps[0]), postread=delta(returned, load)))
    return dict(version=version, profile=profile, flags=flags, count=complete, revision=revision,
                ram=ram, code_bytes=size, preflight=h[10:28], postflight=h[28:46],
                opening=h[46:64], closing=h[64:82], origin=origin, restored=h[83],
                mask=h[84:86], mailbox=mailbox, rows=rows)


def compare(rows):
    groups = defaultdict(list)
    for r in rows:
        if not r["flags"]:
            groups[r["grid"], r["cut"], r["phase"]].append(r)
    for (grid, cut, phase), group in groups.items():
        expected = 25 if grid == "placement" else 12
        if len(group) != expected:
            continue
        ages = [r["age"] for r in group]
        measures = ("clocks", "ordered_from_open", "postread")
        arms = {(r["lead"], r["tail"], r["consumer"]): r for r in group}

        def contrasts(witness, baseline):
            return {m: arms[witness][m] - arms[baseline][m] for m in measures}

        result = dict(grid=grid, cut=cut, phase=phase, bank_match=max(a[0] for a in ages) <= min(a[1] for a in ages))
        if grid == "placement":
            result["lead_minus_sham"] = {t: {x: contrasts((x, t, CONSUMERS[0]), (LEADS[0], t, CONSUMERS[0]))
                                             for x in LEADS[1:]} for t in TAILS}
            result["tail_minus_sham"] = {x: {t: contrasts((x, t, CONSUMERS[0]), (x, TAILS[0], CONSUMERS[0]))
                                             for t in TAILS[1:]} for x in LEADS}
        else:
            result["consumer_minus_independent"] = {
                x: {c: contrasts((x, TAILS[-1], c), (x, TAILS[-1], CONSUMERS[0]))
                    for c in CONSUMERS[1:]} for x in LEADS[:3]}
        yield result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(compare(packet["rows"]))
    if args.check:
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"])
                or (mb and (mb["status"] or not passing_result(mb["result"])))
                or any(not c["bank_match"] for c in packet["contrasts"])):
            raise ValueError(f"RIP1 qualification failed with flags {packet['flags']:#x}")
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
