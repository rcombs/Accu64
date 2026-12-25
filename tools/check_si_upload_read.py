#!/usr/bin/env python3
"""Decode #559 PUR1 direct load timing after a command-free PIF write."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, clocks, delta, half
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">15I")
ROW = Struct(">41I")
SELECTOR = 0xe0
CLOCKS = 2 * PERIOD
AGES = 0, 14, 15, 16, 17, 18, 19, 192
PHASES = 0, 1, 2, 3, 4, 5, 48, 49
MODES = "upload", "store", "rest"
ARMS = [(mode, age * PERIOD, phase) for age in AGES for phase in PHASES for mode in range(len(MODES))]
EXPECTED = 2 * len(ARMS)


def valid(taps):
    return half(taps) in (0, 1) and delta(taps[2], taps[0]) == 3


def after_completion(taps, index, bracket):
    """CPU-clock interval relative to the serial completion observation."""
    return (2 * delta(taps[index], bracket[1]) + half(taps) - 1,
            2 * delta(taps[index], bracket[0]) + half(taps))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, 559, SELECTOR, "PUR1"):
            raise ValueError("Expected a #559 PUR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PUR1 header")
    names = ("magic version stride expected complete flags elapsed code read_pc address "
             "origin ri_before ri_after initial_status initial_mi")
    packet = dict(zip(names.split(), HEADER.unpack_from(raw), strict=True))
    if ((packet["magic"], packet["version"], packet["stride"], packet["expected"])
            != (0x50555231, 1, ROW.size, EXPECTED)
            or packet["complete"] > EXPECTED or len(raw) != HEADER.size + packet["complete"] * ROW.size):
        raise ValueError("Invalid PUR1 layout or packet length")

    rows = []
    for index, raw_row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        mode, dwell, phase, reverse, flags = raw_row[:5]
        visit, slot = divmod(index, len(ARMS))
        plan = ARMS[slot if not visit else -1 - slot]
        if reverse != visit or (mode, dwell, phase) != plan:
            raise ValueError(f"Unexpected PUR1 schedule at row {index}")
        w = raw_row[5:]
        reference, write_open, write_close, opening, close = (
            w[start:start + 3] for start in (0, 6, 9, 24, 27))
        idle, irq = w[12:14], w[14:16]
        row = dict(mode=MODES[mode], dwell=dwell, phase=phase, reverse=bool(reverse), flags=flags,
                   reference=reference, reference_value=w[3], pre=w[4:6], write_open=write_open,
                   write_close=write_close, idle=idle, irq=irq, first_state=w[16:18],
                   completion_state=w[18:20], ack=w[20:24], opening=opening, close=close,
                   value=w[30], post=w[31:33], gate=w[33:35])
        if all(valid(s) for s in (reference, opening, close)):
            relative = clocks(reference, 0, opening, 2)
            row.update(read_clocks=clocks(opening, 2, close, 0), opening_phase=relative % CLOCKS,
                       closing_phase=clocks(reference, 0, close, 0) % CLOCKS, opening_half=half(opening),
                       opening_bridge=(2 * delta(opening[2], packet["origin"]) + half(opening)) % 6)
            if (relative % CLOCKS != phase or (opening[2], half(opening)) != row["gate"]) and not flags:
                raise ValueError(f"PUR1 opening differs from the exact gate at row {index}")
            if mode != 2 and valid(write_open) and valid(write_close) and idle[1] and irq[1]:
                start = write_open[0]
                ready = tuple(max(i, q, key=lambda p: delta(p, start)) for i, q in zip(idle, irq))
                row.update(write_clocks=clocks(write_open, 2, write_close, 0),
                           age_clocks=after_completion(opening, 2, ready),
                           reply_clocks=after_completion(close, 0, ready))
        elif not flags and not packet["flags"]:
            raise ValueError(f"Malformed PUR1 taps at row {index}")
        rows.append(row)

    packet.update(mailbox=mailbox, rows=rows)
    return packet


def span(values):
    return min(values), max(values)


def summarize(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"] and "read_clocks" in row:
            groups[row["mode"], row["dwell"] // PERIOD].append(row)
    print(f"PUR1 {packet['complete']}/{packet['expected']}, flags {packet['flags']:#x}, "
          f"LW {packet['read_pc']:#010x}, PIF {packet['address']:#010x}")
    for (mode, periods), rows in sorted(groups.items()):
        result = (f"{mode:6} {periods:3} periods: LW {span([r['read_clocks'] for r in rows])}, "
                  f"opening halves {sorted({r['opening_half'] for r in rows})}")
        if "age_clocks" in rows[0]:
            result += (f", WR completion to opening {span([t for r in rows for t in r['age_clocks']])}"
                       f", to reply {span([t for r in rows for t in r['reply_clocks']])}")
        print(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        summarize(packet)
    return int(args.check and (packet["flags"] or packet["complete"] != EXPECTED))


if __name__ == "__main__":
    raise SystemExit(main())
