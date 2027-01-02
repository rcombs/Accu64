#!/usr/bin/env python3
"""Decode EPR1 EEPROM STATUS to READ recovery captures."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER_PREFIX = Struct(">4s7I")
HEADERS = {1: Struct(">4s26I"), 2: Struct(">4s27I")}
ROW = Struct(">142I")
MASK = 0xffffffff
SHAPES = ("padded", "plain", "unaddressed", "read", "no-download")


def span(end, start):
    """Bound elapsed Count from two ordered start and end brackets."""
    return [(end[0] - start[1]) & MASK, (end[1] - start[0]) & MASK]


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    magic, version, id_, profile, count, planned, failed, cart = HEADER_PREFIX.unpack_from(raw)
    header = HEADERS.get(version)
    if (magic != b"EPR1" or id_ != 4168 or header is None or profile not in (0, 1, 2, 3, 4)
            or not 0 <= count <= planned or len(raw) != header.size + count * ROW.size):
        raise ValueError("Invalid EPR1 header")
    setup = header.unpack_from(raw)[8:]
    si_error = setup[19] if version == 2 else None
    rows = []
    for w in ROW.iter_unpack(raw[header.size:]):
        shape, errors, origin, phase, bank_lo, bank_hi, ri_end, complete = w[:8]
        transfers = []
        for i in range(4):
            offset = 10 + i * 17
            action = w[offset:offset + 17]
            address, port, gap, ack_wait, *stamp = action
            opened = [stamp[2], stamp[3]]
            irq = stamp[4:6]
            ack = stamp[9:11]
            transfers.append(dict(address=address, direction=port, gap=gap, ack_wait=ack_wait,
                                  issue=opened, opening=stamp[:3], irq=irq, ack=ack, mi=stamp[6],
                                  status=stamp[7], cursor=stamp[8], cleared=stamp[11], ack_mi=stamp[12],
                                  service=span(irq, opened)))
        packets = [Struct(">16I").pack(*w[78 + i * 16:94 + i * 16]).hex() for i in range(4)]
        opening = span(transfers[0]["issue"], [bank_lo, bank_hi])
        prior = transfers[1] if transfers[1]["direction"] else transfers[0]
        gap = span(transfers[2]["issue"], prior["irq"])
        forward = span(transfers[2]["irq"], prior["irq"])
        rows.append(dict(shape=SHAPES[shape], flags=errors, origin=origin, phase=phase, bank=[bank_lo, bank_hi],
                         ri_end=ri_end, complete=complete, opening=opening, gap=gap, turnaround=forward,
                         si_error=w[8] if version == 2 else None,
                         transfers=transfers, packets=packets))
    return dict(id=id_, profile=profile, count=count, planned=planned, failed=failed, cart=cart,
                source=setup[:2], saved_pif=setup[2:18], restored=setup[18], si_error=si_error, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    print(f"EPR1 #{result['id']} /{result['profile']}, {result['count']}/{result['planned']} visits, "
          f"flags {result['failed']:#x}, restored {result['restored']}")
    if result["si_error"] is not None:
        print(f"Inherited SI DMA-error bit: {result['si_error']:#x}")
    for i, row in enumerate(result["rows"]):
        write = row["transfers"][2]
        reply = row["packets"][1][:28]
        print(f"{i:3d} {row['shape']:6s} phase {row['phase']} gap {write['gap']:5d} "
              f"ACK wait {row['transfers'][1]['ack_wait']:3d} measured {row['gap']} "
              f"WR service {write['service']} turnaround {row['turnaround']} reply {reply} flags {row['flags']:#x}")
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    return int(args.check and (result["failed"] or not result["restored"] or result["count"] != result["planned"]))


if __name__ == "__main__":
    raise SystemExit(main())
