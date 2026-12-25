#!/usr/bin/env python3
"""Decode #559 WRM1 clean, modified, and other-bank source conflict visits."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_first_beat import CURSOR, SHAM_CLOCK, SHAM_STATUS, STATUS, WITNESS
from check_si_wr64_refresh import HEADER, ROWS
from check_si_wr64_return import shot
from scope_mailbox import MAILBOX_MAGIC, decode

ARMS = ("clean", "modified", "other-bank write")


def read(path):
    raw = path.read_bytes()
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
        if (mailbox["id"], mailbox["status"]) != (559, 0) or mailbox["parameter"] not in (0x9c, 0xa0, 0xa4):
            raise ValueError("expected a #559 WRM1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRM1 packet")
    header = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (header[0] != 0x57524d31 or header[1] != 1 or header[6] != layout.size
            or len(raw) != HEADER.size + layout.size * header[3]):
        raise ValueError("invalid WRM1 framing")
    groups = defaultdict(dict)
    for row in layout.iter_unpack(raw[HEADER.size:]):
        groups[row[22], row[3], row[21]][row[1] + 1, row[4]] = row
    return header, dict(groups)


def summarize(header, samples):
    sham = [samples[o, SHAM_STATUS] for o in range(29, 43)]
    slow = {row[1] + 1 for row in sham if shot(row) - row[1] - 1 == 25}
    phase, = {o % 3 for o in slow} or {None}
    witness = shot(samples[0, WITNESS]) - shot(samples[0, SHAM_CLOCK])
    cursor = next((o for o in range(29, 43) if samples[o, CURSOR][38] == header[10] + 8), None)
    pch8 = next((o for o in range(29, 43) if samples[o, STATUS][38] & ~8 == 0x681), None)
    return phase, witness, cursor, pch8


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="print each raw status and cursor")
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        header, groups = read(args.packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRM1 /{header[2]:02x} {header[3]}/{header[4]} flags={header[5]:#x} "
          f"source={header[10]:#x} offer PC={header[9]:#x} elapsed={header[7]} Count")
    for (age, bank, arm), samples in sorted(groups.items()):
        print(f"age={age} BANK={bank} {ARMS[arm]} visits={len(samples)}")
        if len(samples) != 58 or not samples[0, WITNESS][35]:
            print("  incomplete timing group")
            if args.rows or header[5]:
                for key, row in sorted(samples.items()):
                    if row[5]:
                        print("  failed", key, f"flags={row[5]:#x}", "trace", row[20:43])
            continue
        phase, clock, cursor, pch8 = summarize(header, samples)
        print(f"  quiet residue {phase}, CPU source {clock} clocks, first cursor {cursor}, first PCH 8 {pch8}")
        if args.rows or header[5]:
            for o in range(29, 43):
                c, s, h = (samples[o, kind] for kind in (CURSOR, STATUS, SHAM_STATUS))
                print(f"  +{o:2} cursor={c[38]:#08x} status={s[38]:#05x} sham={h[38]:#05x} "
                      f"clocks={shot(c)-o}/{shot(s)-o}/{shot(h)-o} flags={(c[5], s[5], h[5])}")
    return int(args.check and (header[5] or header[3] != header[4]))


if __name__ == "__main__":
    raise SystemExit(main())
