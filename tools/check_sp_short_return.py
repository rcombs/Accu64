#!/usr/bin/env python3
"""Decode SSR1's cached and halted-SP short return controls."""
import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s93I")
ROW = Struct(">38I")
PHASES = 6
ARMS = 8
LEADS = (1152, 640)
MASK = 0xffffffff


def diff(a, b):
    return (a - b) & MASK


def half(triplet):
    return diff(triplet[1], triplet[0]) - 1


def valid_triplet(t):
    return half(t) in (0, 1) and diff(t[2], t[0]) == 3


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    (magic, version, ident, profile, count, expected, flags, stride, origin, code, link, bank, restored,
     *state) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"SSR1", 1, ROW.size) or ident not in (4179, 4180)
            or profile not in range(4) or expected != (96 if profile in (1, 2) else 48)
            or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid SSR1 header or packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (ident, profile):
        raise ValueError("Mailbox selection disagrees with SSR1")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        phase, realized, arm, lead, errors, target, ri_before, ri_after, elapsed = w[:9]
        cell = expected - 1 - i if profile in (2, 3) else i
        if (phase, arm, lead) != (cell % PHASES, (cell // PHASES) % ARMS, LEADS[cell // (PHASES * ARMS)]):
            raise ValueError(f"Invalid SSR1 visit coordinates at {i}")
        anchor_open, anchor_close = w[14:17], w[17:20]
        opening, close = w[21:24], w[24:27]
        valid = all(map(valid_triplet, (anchor_open, anchor_close, opening, close)))
        duration = 2 * diff(close[0], opening[2]) + half(close) - half(opening) if valid else None
        actual = 2 * (diff(opening[2], origin) % 3) + half(opening) if valid else None
        closing = 2 * (diff(close[0], origin) % 3) + half(close) if valid else None
        rows.append(dict(phase=phase, realized=realized, arm=arm, lead=lead, flags=errors, target=target,
                         ri=(ri_before, ri_after), clocks=elapsed, duration=duration, actual=actual, closing=closing,
                         si=(w[9], w[29]), mi=(w[10], w[30]), quiet=w[11], bank=w[12:14],
                         anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=w[20],
                         opening=opening, close=close, tag=w[27], prefix=w[28], line=w[33:35],
                         link=w[36], cpu_status=w[37]))
    return dict(id=ident, profile=profile, count=count, expected=expected, flags=flags, origin=origin, code=code,
                close_pc=link, bank_code=bank, restored=restored, mailbox=mailbox,
                before=state[:27], trial=state[27:54], after=state[54:], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    print(json.dumps(p, indent=2))
    if args.check:
        mailbox = p["mailbox"]
        return int(not p["restored"] or p["flags"] != 0 or p["count"] != p["expected"] or
                   any(r["flags"] for r in p["rows"]) or
                   (mailbox is not None and mailbox["result"] != [1, 0, 0, 0]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
