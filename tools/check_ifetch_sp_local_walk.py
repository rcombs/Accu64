#!/usr/bin/env python3
"""Decode local SP walk timing, branch placement and independent store payloads."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s22I")
ROW = Struct(">54I")
TIMING = 128
IDS = {4084: "dmem", 4085: "imem"}


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(raw, *, check=False):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated SLW1 header")
    magic, version, profile, flags, groups, elapsed, *_, ident, pc, origin, count, expected, stride, ri = HEADER.unpack_from(raw)
    if ((magic, version, groups, stride) != (b"SLW1", 1, 1, ROW.size) or ident not in IDS
            or profile not in (0, 1, 2, 3) or expected != (288 if profile in (1, 2) else 144) or count > expected
            or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid SLW1 header or size")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ident, profile, 0):
        raise ValueError("SLW1 mailbox selection differs from its packet")
    rows = []
    for step, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        arm, trips, source, phase, age, bad = w[:6]
        index = expected - 1 - step if profile == 2 else step
        geometry = w[45]
        if (arm, trips, phase, geometry) != (index % 4, 1 << (index // 4 % 3), index // 48, index // 12 % 4):
            raise ValueError(f"unexpected SLW1 arm at visit {step}")
        opened, closed = w[6:9], w[9:12]
        entry, terminal, drain, value, want = w[12:17]
        bank = tuple(w[i:i + 3] for i in range(27, 42, 3))
        row = dict(arm=arm, trips=trips, phase=phase, geometry=geometry, flags=bad, source=source,
                   launch_age=age, open=opened, close=closed, entry=entry, terminal=terminal, drain=drain,
                   value=value, expected_value=want, bank=bank, period_q8_count=w[42:44], pointer=w[46],
                   clocks=w[47], dest=w[48:])
        if not bad & ~TIMING:
            a, c = delta(opened[1], opened[0]), delta(closed[1], closed[0])
            if (a not in (1, 2) or c not in (1, 2) or delta(opened[2], opened[0]) != 4
                    or delta(closed[2], closed[0]) != 3 or 2 * (delta(opened[2], origin) % 3) + a - 1 != phase
                    or 2 * delta(closed[0], opened[2]) + c - a != row["clocks"]):
                raise ValueError(f"invalid SLW1 Count brackets at visit {step}")
            row.update(entry_count=delta(entry, opened[2]), run_count=delta(terminal, entry),
                       drain_count=delta(drain, terminal), return_count=delta(closed[0], drain),
                       bank_age=[delta(opened[2], bank[3][1]), delta(opened[2], bank[3][0])])
        rows.append(row)
    if check and (flags or count != expected or any(r["flags"] for r in rows)
                  or mailbox and not passing_result(mailbox["result"])):
        raise ValueError("SLW1 guest verdict failed")
    return dict(id=ident, execution_bank=IDS[ident], profile=profile, pc=pc, flags=flags, elapsed_count=elapsed,
                count=count, expected=expected, origin=origin, ri=ri, mailbox=mailbox, rows=rows)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packets", nargs="+", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    try:
        print(json.dumps([decode(path.read_bytes(), check=args.check) for path in args.packets], indent=2))
    except (OSError, ValueError) as error:
        p.error(str(error))


if __name__ == "__main__":
    main()
