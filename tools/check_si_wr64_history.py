#!/usr/bin/env python3
"""Decode the #559 WRH1 matched preceding-read scopes."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_refresh import HEADER, ROWS, delta, half
from check_si_wr64_return import shot
from scope_mailbox import MAILBOX_MAGIC, decode


KINDS = {
    11: "prefix-clock", 12: "status-close", 13: "cursor-close",
    14: "status-clock", 15: "status-read", 16: "status-sham-clock", 17: "status-sham-read",
    18: "cursor-clock", 19: "cursor-read", 20: "cursor-sham-clock", 21: "cursor-sham-read",
    22: "solo-clock", 23: "solo-cursor",
}


def read(path):
    raw = path.read_bytes()
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
        if mailbox["id"] != 559 or mailbox["parameter"] not in (0x64, 0x68, 0x6c) or mailbox["status"]:
            raise ValueError("expected a #559 WRH1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRH1 packet")
    header = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (header[0] != 0x57524831 or header[1] != 2 or header[6] != layout.size
            or len(raw) != HEADER.size + layout.size * header[3]):
        raise ValueError("invalid WRH1 framing")
    return header, list(layout.iter_unpack(raw[HEADER.size:]))


def phase(header, row):
    return (2 * delta(row[32], header[11]) + half(row[32:35]) + 7) % 6


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        header, rows = read(args.packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRH1 /{header[2]:02x} {header[3]}/{header[4]} flags={header[5]:#x} DPC={header[11]:#x}")
    groups = defaultdict(dict)
    for r in rows:
        _, target, requested, bank, kind, flags = r[:6]
        groups[(requested, bank)][target, kind] = r
        if flags:
            print(f"guard={requested} BANK={bank} cut={target} {KINDS.get(kind, kind)} "
                  f"phase={phase(header, r)} stamp={shot(r)} first={r[24]:#x} raw={r[38]:#x} flags={flags:#x}")
    for (requested, bank), group in sorted(groups.items()):
        print(f"guard={requested} BANK={bank}")
        for kind in (12, 13):
            entry = group.get((4, kind))
            clock = group.get((4, 11))
            if entry and clock:
                print(f"  {KINDS[kind]} open={shot(clock)} close={shot(entry)} raw={entry[24]:#x}")
        for target, kind in sorted(group):
            if kind not in (15, 19, 23):
                continue
            active = group[target, kind]
            clock = group.get((target, kind - 1))
            if kind == 23 and clock:
                print(f"  solo cursor phase={phase(header, active)} open={shot(clock)} close={shot(active)} "
                      f"advance={active[38] - header[10]}")
                continue
            sham_clock = group.get((target, kind + 1))
            sham = group.get((target, kind + 2))
            if clock and sham_clock and sham:
                print(f"  {KINDS[kind]} phase={phase(header, active)} PC={header[9] + 4 * active[23]:#x} "
                      f"open={shot(clock)}/{shot(sham_clock)} close={shot(active)}/{shot(sham)} "
                      f"first={active[24]:#x}/{sham[24]:#x} second={active[38]:#x}/{sham[38]:#x} "
                      f"BANK Count brackets {delta(active[32], active[12])}..{delta(active[32], active[8])}/"
                      f"{delta(sham[32], sham[12])}..{delta(sham[32], sham[8])}")
    return int(args.check and (header[5] or header[3] != header[4]))


if __name__ == "__main__":
    raise SystemExit(main())
