#!/usr/bin/env python3
"""Decode JID1 idle Joybus descriptor captures."""
import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as unwrap
else:
    from scope_mailbox import decode as unwrap


TEST = 4199
HEADER = Struct(">4s15I")
ROW = Struct(">62I")
MASK = 0xffffffff
PERIOD = 96
GUARD_SKEW, IRQ_SKEW, IDLE_SKEW = 3, 32, PERIOD
IMAGES = ("terminator", "skips", "padded-skips")
HISTORIES = ("stale", "reparsed")


def half(taps):
    return (taps[1] - taps[0] - 1) & MASK


def clocks(start, stop):
    return 2 * ((stop[0] - start[0]) & MASK) + half(stop) - half(start)


def bracket(reference, low, high):
    return (2 * ((low - reference[0]) & MASK) - half(reference),
            2 * ((high - reference[0]) & MASK) - half(reference) + 1)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = unwrap(raw)
    (magic, version, stride, expected, complete, flags, profile, elapsed, code, offer_pc,
     poll_pc, load_pc, origin, destination, ri_before, ri_after) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"JID1", 1, ROW.size) or profile not in (0, 1, 2)
            or not 0 <= complete <= expected or len(raw) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid idle descriptor capture")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (TEST, profile):
        raise ValueError("Mailbox selection disagrees with JID1")
    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        t = w[26:]
        reference = t[3:6]
        idle = irq = slot = load_open = load_close = None
        if t[23] and t[25]:
            idle = bracket(reference, t[22], t[23])
            irq = bracket(reference, t[24], t[25])
            # Retain the raw edges and derive the slot bracket using
            # the independent publication allowances used by JID1.
            left = max(idle[0] - IDLE_SKEW, irq[0] - IRQ_SKEW)
            right = min(idle[1], irq[1]) + GUARD_SKEW
            slot = (left + PERIOD - 1) // PERIOD, right // PERIOD
        if t[15]:
            load_open = clocks(reference, t[12:15])
            load_close = clocks(reference, t[15:18])
        rows.append(dict(image=IMAGES[w[0]], history=HISTORIES[w[1]], phase=w[2], reverse=w[3],
                         flags=w[4], fault=w[5], parse_control=w[6], transport_control=w[7],
                         status=w[8], mi=w[9], packet=w[10:26], opening=t[:3], reference=reference,
                         offer=t[6:9], poll=t[9:12], load_open=t[12:15], load_close=t[15:18],
                         guard=t[18], value=t[19], first_poll=t[20], dram=t[21],
                         idle=t[22:24], irq=t[24:26], edges=t[26:30], ack=t[30:34],
                         inherited_error=t[34],
                         idle_clocks=idle, irq_clocks=irq, terminal_slots=slot,
                         load_open_clocks=load_open, load_close_clocks=load_close))
    return dict(expected=expected, complete=complete, flags=flags, profile=profile, elapsed=elapsed,
                code=code, offer_pc=offer_pc, poll_pc=poll_pc, load_pc=load_pc, origin=origin,
                destination=destination, ri_before=ri_before, ri_after=ri_after,
                mailbox=mailbox, rows=rows)


def valid_si_state(row):
    error = row["inherited_error"]
    first_status, first_mi, final_status, final_mi = row["edges"]
    _, _, ack_status, ack_mi = row["ack"]
    return (error in (0, 8) and bool(first_status & 3) and first_status & 0x1008 == error
            and not first_mi & 2 and final_status & 0x100b == (0x1000 | error) and bool(final_mi & 2)
            and ack_status & 0x100b == error and not ack_mi & 2
            and row["status"] & 0x100b == error and not row["mi"] & 2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    print(json.dumps(p, indent=2))
    if args.check:
        mailbox = p["mailbox"]
        return int(p["flags"] != 0 or p["complete"] != p["expected"]
                   or any(r["flags"] or not valid_si_state(r) for r in p["rows"])
                   or (mailbox is not None and mailbox["result"] != [1, 0, 0, 0]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
