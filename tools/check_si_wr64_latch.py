#!/usr/bin/env python3
"""Decode #559 WRL1 matched SWS1 and isolated SI_STATUS returns."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_refresh import HEADER, ROWS, delta, half, offer_age
from check_si_wr64_return import quiet_phases, shot
from scope_mailbox import MAILBOX_MAGIC, decode


# Accept selectors from the original qualification receipts too.
PROFILES = (0x78, 0x7c, 0x80, 0x84, 0x88, 0x8c)
PREFIX_CLOCK, PREFIX_LOAD = 24, 25
STATUS = 6
MASK_ERROR = ~8


def read(path):
    raw = path.read_bytes()
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRL1 header")
    header = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (header[:2] != (0x57524c31, 1) or header[2] not in PROFILES or header[6] != layout.size
            or len(raw) != HEADER.size + header[3] * layout.size):
        raise ValueError("invalid WRL1 framing")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (559, header[2], 0):
        raise ValueError("expected a #559 WRL1 mailbox")
    return header, list(layout.iter_unpack(raw[HEADER.size:]))


def count_bracket(row):
    # SWS1 stamp[1] minus offer[1], then stamp[2] minus offer[0].
    return delta(row[23], row[20]), delta(row[35], row[34])


def summarize(header, rows, verbose):
    groups = defaultdict(lambda: defaultdict(dict))
    for row in rows:
        groups[row[22], row[2], row[3]][row[1] + 1][row[4]] = row
    for key, samples in sorted(groups.items()):
        isolated = {gap: pair[STATUS] for gap, pair in samples.items() if STATUS in pair}
        phase = quiet_phases({key: samples})[key]
        prefix_clock = next((pair[PREFIX_CLOCK] for pair in samples.values() if PREFIX_CLOCK in pair), None)
        prefix = next((pair[PREFIX_LOAD] for pair in samples.values() if PREFIX_LOAD in pair), None)
        first_8 = min((gap for gap, row in isolated.items() if row[38] & MASK_ERROR == 0x681), default=None)
        if prefix_clock is None or prefix is None:
            print(f"age={key[0]} guard={key[1]} bank={key[2]} incomplete prefix")
            continue
        opening, close = shot(prefix_clock), shot(prefix)
        pif = (2 * delta(prefix[29], header[11]) + half(prefix[29:32])) % 6
        bank_guard = offer_age(prefix)
        matched = isolated.get(opening)
        matched_text = f"{shot(matched)}={matched[38]:#05x}" if matched else "missing"
        print(f"age={key[0]} guard={key[1]} bank={key[2]} pif-phase={pif} sham-slow={phase} "
              f"bank-guard={bank_guard[0]:.1f}..{bank_guard[1]:.1f} CPU "
              f"prefix={opening}/{close}={prefix[38]:#05x} first={prefix[24]:#05x} "
              f"Count={count_bracket(prefix)} isolated={matched_text} first-681={first_8}")
        if verbose:
            print("  isolated " + " ".join(
                f"{gap}/{shot(row)}={row[38]:#05x}" for gap, row in sorted(isolated.items())))
    for row in rows:
        if row[5]:
            print(f"flag age={row[22]} guard={row[2]} bank={row[3]} opening={row[1] + 1} kind={row[4]} "
                  f"stamp={shot(row)} prior={row[7]:#05x} value={row[38]:#05x} flags={row[5]:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        header, rows = read(args.packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRL1 /{header[2]:02x} {header[3]}/{header[4]} flags={header[5]:#x} "
          f"elapsed={header[7]} Count PC={header[9]:#010x} DPC={header[11]:#010x}")
    summarize(header, rows, args.rows)
    return int(args.check and (header[5] or header[3] != header[4]))


if __name__ == "__main__":
    raise SystemExit(main())
