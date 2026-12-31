#!/usr/bin/env python3
"""Decode SBD1 store/sham timing, branch path, and closing phase."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

ID = 4088
HEADER = Struct(">4s21I")
ROW = Struct(">53I")
TIMING = 128
MODES = ("alu", "untaken", "taken-fallthrough", "separate-target")


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(raw, *, check=False):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated SBD1 header")
    magic, version, profile, flags, groups, elapsed, *_, pc, origin, count, expected, stride, ri = HEADER.unpack_from(raw)
    if ((magic, version, groups, stride) != (b"SBD1", 1, 1, ROW.size) or profile not in (0, 1, 2, 3)
            or expected != (384 if profile in (1, 2) else 96) or count > expected
            or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid SBD1 header or packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, profile, 0):
        raise ValueError("SBD1 mailbox selection differs from the packet")
    rows = []
    for step, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        store, trips, address, phase, age, bad = w[:6]
        distance, mode, cut, duration, operand = w[45:50]
        index = expected - 1 - step if profile == 2 else step
        if (store, trips, mode, distance, phase, cut) != (
                index % 2, 1, index // 2 % 4, index // 8 % 4 + 1, index // 32 % 6, index // 192):
            raise ValueError(f"unexpected SBD1 visit at row {step}")
        opened, closed = w[6:9], w[9:12]
        entry, terminal, drain, marker, expected_marker = w[12:17]
        bank = tuple(w[i:i + 3] for i in range(27, 42, 3))
        row = dict(store=bool(store), mode=MODES[mode], distance=distance, phase=phase, cut=cut, address=address,
                   flags=bad, launch_age=age, open=opened, close=closed, entry=entry, terminal=terminal,
                   drain=drain, marker=marker, expected_marker=expected_marker, clocks=duration, operand=operand,
                   dest=w[50:], bank=bank, period_q8_count=w[42:44])
        if not bad & ~TIMING:
            a, c = delta(opened[1], opened[0]), delta(closed[1], closed[0])
            if (a not in (1, 2) or c not in (1, 2) or delta(opened[2], opened[0]) != 4
                    or delta(closed[2], closed[0]) != 3 or 2 * (delta(opened[2], origin) % 3) + a - 1 != phase
                    or 2 * delta(closed[0], opened[2]) + c - a != duration):
                raise ValueError(f"SBD1 has inconsistent Count witnesses at row {step}")
            row.update(entry_count=delta(entry, opened[2]), run_count=delta(terminal, entry),
                       drain_count=delta(drain, terminal), return_count=delta(closed[0], drain),
                       close_phase=(2 * delta(closed[0], origin) + c - 1) % 6,
                       bank_age=[delta(opened[2], bank[3][1]), delta(opened[2], bank[3][0])])
        rows.append(row)
    if check and (flags or count != expected or any(row["flags"] for row in rows)
                  or mailbox and not passing_result(mailbox["result"])):
        raise ValueError("SBD1 guest verdict failed")
    return dict(profile=profile, count=count, expected=expected, flags=flags, pc=pc, origin=origin, ri=ri,
                elapsed_count=elapsed, mailbox=mailbox, rows=rows)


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
