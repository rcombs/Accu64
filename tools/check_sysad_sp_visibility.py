#!/usr/bin/env python3
"""Decode #1516 SVW1 posted-store visibility and semaphore observations."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">24I")
ROW = Struct(">32I")
FORMS = ("no-posts", "one", "two", "four", "spaced-four")
SCOUT_OBSERVERS = ("marker-first", "semaphore-first", "semaphore-only", "marker-only",
                   "rsp-only", "marker-without-semaphore")
OBSERVERS = (*SCOUT_OBSERVERS[:4], "marker-late-only", "semaphore-early-only", *SCOUT_OBSERVERS[4:])
SCOUT_DELAYS = (52, 64, 76, 84, 92, 100, 108, 116, 124, 132, 140, 156, 172)
DELAYS = (range(84, 95), range(86, 101), range(92, 104), range(107, 121), (*range(64, 77), *range(84, 95)))
ABSENT = 0xffff
OLD_MARKER = 0x4e3f1c81
FIELDS = """form observer phase delay flags edge_lo edge_hi stop release_lo release_hi
            early0 early1 early2 adjacent0 adjacent1 adjacent2 close0 close1 close2 cpu finish
            offered marker rsp settled latched status pc mi after ri_before ri_after""".split()


def elapsed(end, start):
    return (end - start) & 0xffffffff


def half(row, name):
    stamp = [row[f"{name}{i}"] for i in range(3)]
    phase = elapsed(stamp[1], stamp[0]) - 1
    return phase if phase in (0, 1) and elapsed(stamp[2], stamp[0]) == 3 else None


def winner(cpu, rsp):
    if cpu == ABSENT or rsp == ABSENT:
        return "single-or-none"
    if (cpu, rsp) == (0, 1):
        return "cpu"
    if (cpu, rsp) == (1, 0):
        return "rsp"
    return "ambiguous"


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SVW1 header")
    h = HEADER.unpack_from(data)
    magic, version, stride, profile, count, expected, flags, duration = h[:8]
    if (magic, stride) != (0x53565731, ROW.size) or version not in (1, 2) or profile not in (0x39, 0x3a):
        raise ValueError("unknown SVW1 wire layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1516, profile, 0):
        raise ValueError("SVW1 selector mismatch")
    observers = SCOUT_OBSERVERS if version == 1 else OBSERVERS
    grids = (SCOUT_DELAYS,) * len(FORMS) if version == 1 else DELAYS
    order = [(form, observer, phase, delay) for form, grid in enumerate(grids)
             for observer, phase, delay in product(range(len(observers)), range(2), grid)]
    if profile == 0x3a:
        order.reverse()
    if (expected != len(order) or count > expected or
            len(data) != HEADER.size + count * ROW.size):
        raise ValueError("SVW1 schedule size mismatch")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if words[:4] != order[i]:
            raise ValueError(f"SVW1 visit is out of order at row {i}")
        r = dict(zip(FIELDS, words, strict=True))
        r["form"], r["observer"] = FORMS[r["form"]], observers[r["observer"]]
        before, after = half(r, "adjacent"), half(r, "close")
        r["cpu_bracket_clocks"] = (2 * elapsed(r["close0"], r["adjacent0"]) + after - before
                                   if before is not None and after is not None else None)
        r["launch_width_count"] = elapsed(r["release_hi"], r["release_lo"])
        r["opening_since_release_count"] = [elapsed(r["adjacent0"], r[k])
                                            for k in ("release_hi", "release_lo")]
        r["marker_state"] = ("absent" if r["marker"] == ABSENT else
                             "old" if r["marker"] == OLD_MARKER else
                             "new" if r["marker"] == r["offered"] else "invalid")
        r["winner"] = winner(r["cpu"], r["rsp"])
        rows.append(r)
    return dict(version=version, profile=profile, count=count, expected=expected, flags=flags, duration=duration, cpu=h[8],
                release=h[9], body=h[10], spaced=h[11], adjacent=h[12], read=h[13], imem=h[14],
                slots=h[15], break_pc=h[16], marker=h[17], result=h[18], clear=h[19], dma=h[20:],
                mailbox=mailbox, rows=rows)


def compare_orders(a, b):
    fields = ("form", "observer", "phase", "delay")
    order = {tuple(r[k] for k in fields): r for r in b["rows"]}
    differences = []
    for first in a["rows"]:
        key = tuple(first[k] for k in fields)
        second = order.get(key)
        if second is None:
            raise ValueError(f"missing SVW1 reciprocal visit {key}")
        if any(first[k] != second[k] for k in ("winner", "marker_state", "cpu_bracket_clocks")):
            differences.append(dict(form=key[0], observer=key[1], phase=key[2], delay=key[3],
                                    winner=[first["winner"], second["winner"]],
                                    marker=[first["marker_state"], second["marker_state"]],
                                    cpu_clocks=[first["cpu_bracket_clocks"], second["cpu_bracket_clocks"]]))
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.reciprocal:
            reverse = decode(args.reciprocal.read_bytes())
            if (packet["profile"], reverse["profile"]) != (0x39, 0x3a):
                raise ValueError("expected forward and reverse SVW1")
            packet["order_differences"] = compare_orders(packet, reverse)
        print(json.dumps(packet, indent=2))
        for scope in (packet, reverse) if args.reciprocal else (packet,):
            if args.check and (scope["flags"] or scope["count"] != scope["expected"] or scope["clear"] or
                               (scope["mailbox"] and not passing_result(scope["mailbox"]))):
                raise ValueError("SVW1 did not pass")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
