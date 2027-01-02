#!/usr/bin/env python3
"""Decode SWT1 SP store-width, load and dependent-use timing captures."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s13I")
ROW = struct.Struct(">44I")
MASK = 0xffffffff
WIDTHS = ("sb", "sh", "sw", "sd")
BANKS = ("imem", "dmem")
VISITS = 2 * len(WIDTHS) * len(BANKS) * 36


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWT1 header")
    magic, version, test_id, profile, expected, count, stride, flags, origin, *setup = HEADER.unpack_from(raw)
    first_gap = setup[4]
    if ((magic, version, stride) != (b"SWT1", 1, ROW.size) or test_id not in (4162, 4163, 4164)
            or profile not in range(7) or first_gap != (max(profile - 1, 0) // 2) * 2
            or expected != VISITS or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid SWT1 header or length")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        gap, width, bank, store, mode, phase, clocks, errors, sp = w[:9]
        cell = expected - 1 - i if profile and not profile % 2 else i
        route = cell // 36
        if ((gap, width, bank, store, mode, phase)
                != (first_gap + route // 8, route // 2 % 4, route % 2, cell // 18 % 2, cell // 6 % 3, cell % 6)):
            raise ValueError(f"Unexpected SWT1 row {i}")
        opened, closed, edge = w[27:30], w[30:33], w[33:35]
        rows.append(dict(gap=gap, width=WIDTHS[width], bank=BANKS[bank], store=bool(store), mode=mode,
                         phase=phase, clocks=clocks, flags=errors, sp=sp, words=(w[9:15], w[15:21]),
                         intact=w[21], operand=(w[22] << 32) | w[23], addresses=w[24:26],
                         origin=w[26], opened=opened, closed=closed, edge=edge, ri=w[35:37],
                         ri_close=w[37], loaded=w[38], result=w[39], alu=w[40], marker=w[41],
                         done=w[42], bank_age=[(opened[2] - t) & MASK for t in reversed(edge)]))
    return dict(id=test_id, profile=profile, expected=expected, count=count, flags=flags,
                origin=origin, code=setup[:2], sp=setup[2], restored=setup[3], first_gap=first_gap, rows=rows)


def contrasts(rows):
    matched = {(r["gap"], WIDTHS.index(r["width"]), BANKS.index(r["bank"]),
                r["phase"], r["store"], r["mode"]): r for r in rows}
    for key in sorted({key[:4] for key in matched}):
        gap, width, bank, phase = key
        arms = [matched.get((*key, store, mode)) for store in (False, True) for mode in range(3)]
        if not all(arms):
            continue
        off, load, use, st, st_load, st_use = (r["clocks"] for r in arms)
        yield dict(gap=gap, width=WIDTHS[width], bank=BANKS[bank], phase=phase,
                   absolute=[off, load, use, st, st_load, st_use], store=st - off,
                   load=[load - off, st_load - st], use=[use - load, st_use - st_load],
                   store_by_load=(st_load - st) - (load - off),
                   store_by_use=(st_use - st_load) - (use - load),
                   common_age=[max(r["bank_age"][0] for r in arms), min(r["bank_age"][1] for r in arms)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(contrasts(packet["rows"]))
    print(f"SWT1 #{packet['id']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["contrasts"]:
        print(row)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and (packet["flags"] or not packet["restored"] or packet["count"] != packet["expected"]
                               or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
