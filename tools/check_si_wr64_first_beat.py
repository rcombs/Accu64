#!/usr/bin/env python3
"""Decode the #559 WRB1 source-row and first-service sweep."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_refresh import HEADER, ROWS, delta, half, offer_age
from check_si_wr64_return import shot, ticks
from scope_mailbox import MAILBOX_MAGIC, decode


CLOCK, STATUS, CURSOR, SHAM_CLOCK, SHAM_STATUS, WITNESS = range(40, 46)
NAMES = ("clock", "status", "cursor", "sham-clock", "sham-status", "row-witness")


def read(path):
    raw = path.read_bytes()
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRB1 header")
    head = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (head[:2] != (0x57524231, 1) or head[2] not in (0x90, 0x94, 0x98)
            or head[6] != layout.size or len(raw) != HEADER.size + head[3] * layout.size):
        raise ValueError("invalid WRB1 framing")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (559, head[2], 0):
        raise ValueError("expected a #559 WRB1 mailbox")
    return head, list(layout.iter_unpack(raw[HEADER.size:]))


def group(rows):
    groups = defaultdict(dict)
    for row in rows:
        if CLOCK <= row[4] <= WITNESS:
            groups[row[22], row[3], row[21]][row[1] + 1, row[4]] = row
    return groups


def changes(samples):
    previous = None
    for gap, value in samples:
        if value != previous:
            yield gap, value
        previous = value


def show(head, rows, verbose):
    for (age, bank, treatment), samples in sorted(group(rows).items()):
        witness = samples.get((0, WITNESS))
        if witness is None:
            continue
        phase = (2 * delta(witness[29], head[11]) + half(witness[29:32])) % 6
        quiet = [gap % 3 for gap in range(29, 32)
                 if (gap, SHAM_STATUS) in samples and shot(samples[gap, SHAM_STATUS]) - gap == 25]
        lo, hi = offer_age(witness)
        print(f"age={age} bank={bank} displaced={treatment} primer={witness[20]:#08x} "
              f"pif-phase={phase} quiet-slow={quiet} BANK={lo:.1f}..{hi:.1f} "
              f"source-LW={shot(witness)} CPU clocks")
        for kind, name in ((STATUS, "status"), (CURSOR, "cursor")):
            apertures = [(gap, row[38] & ~8 if kind == STATUS else row[38] - head[10])
                         for (gap, arm), row in sorted(samples.items()) if arm == kind]
            print(f"  {name} " + " ".join(f"{gap}:{value:#x}" for gap, value in changes(apertures)))
        for (gap, kind), row in sorted(samples.items()):
            if verbose or row[5]:
                launch = ticks(row, 29, 32) + 7
                prime = 2 * delta(row[23], row[32]) - half(row[32:35]) - 7
                print(f"  {gap:2} {NAMES[kind - CLOCK]:11} launch={launch} "
                      f"primer-close={prime}..{prime + 1} word={row[24]:#010x} "
                      f"stamp={shot(row)} value={row[38]:#010x} flags={row[5]:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        head, rows = read(args.packet)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRB1 /{head[2]:02x} {head[3]}/{head[4]} flags={head[5]:#x} "
          f"elapsed={head[7]} Count source={head[10]:#08x} offer={head[9]:#010x}")
    show(head, rows, args.rows)
    return int(args.check and (head[5] or head[3] != head[4]))


if __name__ == "__main__":
    raise SystemExit(main())
