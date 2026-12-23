#!/usr/bin/env python3
"""Decode #2848's fixed-PC resident load and transfer measurements."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
ROW = Struct(">24I8Q")
OPS = ("beqz", "bnez", "addu", "mthi", "mtlo", "mtc0-taglo", "mfhi", "ld-lw", "lw-ld")
USES = ("no-load", "independent", "dependent")
PHASES = 6
ARMS = [
    (op, use, gap, taken)
    for op in range(len(OPS))
    for taken in range(2 if op < 2 else 1)
    for use in range(3 if op < 6 else 2)
    for gap in range(1 if use == 0 else 2)
]


def signed(word):
    return word - (1 << 32) if word >= 1 << 31 else word


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RLT1 packet")
    (magic, version, parameter, count, expected, flags, origin, elapsed, code,
     consumer, close, frame, live, stride, video, _) = HEADER.unpack_from(raw)
    if (magic != 0x524c5431 or version != 1 or parameter not in (0, 1) or
            count > expected or expected != len(ARMS) * PHASES or stride != ROW.size or
            len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid RLT1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2848, parameter, 0):
        raise ValueError("RLT1 mailbox selection differs from the packet")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        index, op, use, gap, taken, phase, row_flags, clocks = words[:8]
        cell = expected - 1 - i if parameter else i
        if (index, phase) != divmod(cell, PHASES) or (op, use, gap, taken) != ARMS[index]:
            raise ValueError(f"Invalid RLT1 visit at row {i}")
        rows.append(dict(index=index, op=OPS[op], use=USES[use], gap=gap, taken=bool(taken),
                         phase=phase, flags=row_flags, clocks=clocks, stamps=words[8:14],
                         path=words[14], taglo=words[15], tags=words[16:20],
                         saved_tags=words[20:22], restored_tags=words[22:24], loaded=words[24],
                         value=words[25], hi=words[26], lo=words[27], saved_hi=words[28],
                         saved_lo=words[29], restored_hi=words[30], restored_lo=words[31]))
    return dict(parameter=parameter, count=count, expected=expected, flags=flags, origin=origin,
                elapsed=elapsed, code=code, consumer=consumer, close=close, frame=frame,
                live=live, video=video, rows=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete witnesses and a passing mailbox verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f"RLT1 {packet['count']}/{packet['expected']}, flags {packet['flags']:#x}, "
          f"elapsed {packet['elapsed']} Count")
    for row in packet["rows"]:
        print(f"{row['op']:10} {row['use']:11} gap {row['gap']} taken {int(row['taken'])} "
              f"phase {row['phase']}: {row['clocks']} clocks, path {row['path']}, flags {row['flags']:#x}")
    if args.check:
        if packet["mailbox"]:
            kind, value, low, high = packet["mailbox"]["result"]
            if kind != 8 or not signed(low) <= signed(value) <= signed(high):
                return 1
        return int(packet["flags"] or packet["count"] != packet["expected"] or
                   any(row["flags"] for row in packet["rows"]))


if __name__ == "__main__":
    raise SystemExit(main())
