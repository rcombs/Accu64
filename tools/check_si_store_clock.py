#!/usr/bin/env python3
"""Decode #559/0x2c command-free PIF store and read clocks."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">14I")
ROW = Struct(">37I")
HISTORIES = ("quiet", "recent-read", "recent-upload")
OFFER_AGES = (8256, 288, 7296)
READ_AGES = (1024, 1792, 1920, 2048, 2112, 4096)
PROFILES = [(phase, 0) for phase in range(96)] + [
    (phase, delay) for phase in (0, 1, 24, 25, 48, 49, 72, 73) for delay in READ_AGES
]
COORDINATES = [(history, phase, delay) for history in range(3) for phase, delay in PROFILES]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, 559, 0x2C, "PWC1"):
            raise ValueError("Expected a #559/0x2c PWC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PWC1 packet")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x50574331, 1, ROW.size) or h[4] != 2 * len(COORDINATES):
        raise ValueError("Unexpected PWC1 header")
    if h[3] > h[4] or len(raw) != HEADER.size + h[3] * ROW.size:
        raise ValueError("Unexpected PWC1 length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(index, len(COORDINATES))
        expected = COORDINATES[-1 - cell if visit else cell]
        if w[:4] != (visit, *expected):
            raise ValueError(f"Unexpected PWC1 coordinate at row {index}")
        order, history, phase, delay, flags, word, guard, ack_status, ack_mi = w[:9]
        ref, offer, stored, opened, closed = [w[i:i + 3] for i in range(9, 24, 3)]
        row = dict(order=order, history=HISTORIES[history], phase=phase, delay=delay, flags=flags,
                   reference=ref, offer=offer, store_close=stored, read_open=opened, read_close=closed,
                   values=dict(reference=w[24], read=w[25], word=word, guard=guard),
                   pre_status=w[26], pre_mi=w[27], upload=w[28:30],
                   idle=w[30:32], irq=w[32:34], first_status=w[34], done_status=w[35], done_mi=w[36],
                   ack_status=ack_status, ack_mi=ack_mi)
        rows.append(row)
        if row["offer"] != (0, 0, 0):
            row["offer_phase_clocks"] = clocks(ref, 0, offer, 0) - 2 * OFFER_AGES[history]
            row["store_clocks"] = clocks(offer, 2, stored, 0)
            row["idle_from_offer"] = [delta(s, offer[0]) for s in row["idle"]]
            row["irq_from_offer"] = [delta(s, offer[0]) for s in row["irq"]]
            row["reference_half"] = half(ref)
        if closed != (0, 0, 0):
            row["read_from_offer_clocks"] = clocks(offer, 0, opened, 0)
            row["return_from_offer_clocks"] = clocks(offer, 0, closed, 0)
            row["return_from_reference_clocks"] = clocks(ref, 0, closed, 0)
            row["return_clocks"] = clocks(opened, 2, closed, 0)
    return dict(mailbox=mailbox, complete=h[3], expected=h[4], flags=h[5], elapsed=h[6],
                code=h[7], store_pc=h[8], read_pc=h[9], initial_status=h[10], initial_mi=h[11],
                ri=h[12:14], rows=rows)


def passes(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        return False
    mailbox = packet["mailbox"]
    if mailbox is None or mailbox["result"] == [1, 0, 0, 0]:
        return True
    kind, value, low, high = mailbox["result"]
    return kind == 8 and delta(value, low) <= delta(high, low)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require the complete passing scope")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    print(json.dumps(packet, indent=2))
    return int(args.check and not passes(packet))


if __name__ == "__main__":
    raise SystemExit(main())
