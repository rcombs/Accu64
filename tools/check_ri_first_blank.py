#!/usr/bin/env python3
"""Decode the RFP1 first-blank BANK edge and poll witnesses."""

import argparse
from collections import Counter
from fractions import Fraction
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">92I")
MASK = 0xffffffff
BANK = 0x10000
PERIOD = 2979
MODES = ("running-early", "running-late", "first-early", "first-late", "later-stopped")
ARMS = ("no-shot", "vi-single", "ri-single", "vi-train", "ri-train")
CATEGORIES = ("ordinary", "after-bracket", "omitted")


def signed(value):
    return ((value + (1 << 31)) & MASK) - (1 << 31)


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RFP1 header")
    magic, version, stride, profile, count, flags, elapsed, origin, initial, final, *vi = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"RFP1", 1, ROW.size) or not 0 <= profile <= 20
            or count > (670 if profile else 50) or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid RFP1 header or length")

    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        flags_row, clocks, category, opening = w[:4]
        r = w[4:]
        taps = [r[i:i + 3] for i in range(0, 72, 3)]
        target, gate, complete, mode, control, cut, bank, origin_row, prefix, arm = r[78:]
        if mode >= len(MODES) or arm >= len(ARMS) or category >= len(CATEGORIES):
            raise ValueError("Invalid RFP1 row")
        stamps = r[72:78]
        phase = 2 * (((stamps[2] - origin_row) & MASK) % 3) + (stamps[1] - stamps[0] - 1)
        rows.append(dict(mode=MODES[mode], arm=ARMS[arm], category=CATEGORIES[category],
                         prefix=bool(prefix), bank=bool(bank), cut=signed(cut), opening=signed(opening),
                         target=target, gate=gate, origin=origin_row, phase=phase, complete=complete,
                         control=control, clocks=clocks, flags=flags_row, stamps=stamps,
                         pre=list(zip(taps[0:6:2], taps[1:6:2])),
                         post=list(zip(taps[6:10:2], taps[7:10:2])),
                         before=taps[10], after=taps[11], mid=taps[12], blank=taps[13],
                         beam=taps[14], beam_after=taps[15], prefix_taps=taps[16:18],
                         bridge=taps[18:21], shots=taps[21:24]))
    return dict(profile=profile, count=count, flags=flags, elapsed=elapsed, origin=origin,
                initial=initial, final=final, vi=vi, rows=rows)


def edge_bounds(row):
    """Enclose the subject edge on the common train, in Count from target."""
    start = -6 if row["mode"] == "later-stopped" else -3
    edges = [*enumerate(row["pre"], start), *enumerate(row["post"], 1)]
    base = row["target"]
    obs = [(i, signed(a[0] - base), signed(b[2] - base)) for i, (a, b) in edges]
    low, high = Fraction(PERIOD - 2), Fraction(PERIOD + 2)
    for n, (i, lo, hi) in enumerate(obs):
        for j, after_lo, after_hi in obs[n + 1:]:
            low = max(low, Fraction(after_lo - hi, j - i))
            high = min(high, Fraction(after_hi - lo, j - i))
    if low > high:
        return None
    return (max(lo - max(i * low, i * high) for i, lo, _ in obs),
            min(hi - min(i * low, i * high) for i, _, hi in obs))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(f"RFP1 profile {packet['profile']}, {packet['count']} visits, flags {packet['flags']:#x}")
    for key, count in sorted(Counter((r["mode"], r["arm"], r["category"]) for r in packet["rows"]).items()):
        print(*key, count)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and (packet["flags"] or packet["count"] != (670 if packet["profile"] else 50)
                               or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
