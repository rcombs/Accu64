#!/usr/bin/env python3
"""Decode #4012 WRT1 and display phase-matched SP word-read contrasts."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

ID = 4012
HEADER = Struct(">32I")
ROWS = {1: Struct(">18I3i4I"), 2: Struct(">19I3i4I"), 3: Struct(">20I5i4I")}
MASK = (1 << 32) - 1
LENGTHS = (1, 16, 96)


def delta(later, earlier):
    return (later - earlier) & MASK


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, ID, "WRT1"):
            raise ValueError("Expected a #4012 WRT1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated WRT1 header")
    h = HEADER.unpack_from(raw)
    if h[0] != 0x57525431 or h[1] not in ROWS or h[2] not in (0, 1, 2, 3):
        raise ValueError("Unsupported WRT1 layout")
    version = h[1]
    layout = ROWS[version]
    if len(raw) != HEADER.size + h[3] * layout.size:
        raise ValueError("Unexpected WRT1 packet length")
    profile, count, flags, origin, elapsed, runner, horizontal, leap = h[2:10]
    phases = (0, 2, 5) if profile == 0 and version < 3 else range(6)
    cells = [6 * case + phase for case in range(3 * 32) for phase in phases]
    if profile == 2:
        cells.reverse()
    if count > len(cells) or (count != len(cells) and not flags):
        raise ValueError("Unexpected WRT1 visit count")
    rows = []
    for i, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        cell, bad, clocks, duration, first = w[13:18]
        terminal = w[18] if version >= 2 else None
        contrast = 17 + version
        if cell != cells[i]:
            raise ValueError(f"Unexpected WRT1 visit {i}")
        case, phase = divmod(cell, 6)
        length, form = divmod(case, 32)
        rows.append(dict(
            cell=cell, length=LENGTHS[length], phase=phase, load=bool(form & 1),
            observer=bool(form & 2), slots=3 if form & 4 else 2,
            dependent=bool(form & 8), issuer="imem" if form & 16 else "cached",
            flags=bad, clocks=clocks, elapsed_count=duration,
            opening_half=delta(w[1], w[0]) - 1, closing_half=delta(w[4], w[3]) - 1,
            closing_phase=(phase + clocks) % 6,
            contrast_clocks=w[contrast], contrast_count=w[contrast + 1], contrast_first_count=w[contrast + 2],
            stamps=w[:6], edge=w[6:8], signature=w[8], first_open=w[10], first_close=w[9],
            first_count=first, terminal=terminal, ri=w[11], end=w[12], words=w[-4:],
            refresh_edges=w[19] if version >= 3 else None,
            sustained_clocks=w[contrast + 3] if version >= 3 else None,
            sustained_count=w[contrast + 4] if version >= 3 else None,
        ))
    return dict(version=h[1], profile=profile, complete=count, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, horizontal=horizontal, leap=leap, before=h[10:21],
                after=h[21:32], rows=rows)


def check(packet):
    if packet["flags"]:
        raise ValueError(f"WRT1 guest failure {packet['flags']:#x}")
    cells = {r["cell"]: r for r in packet["rows"]}
    for r in cells.values():
        if r["flags"] or r["closing_half"] != r["closing_phase"] % 2:
            raise ValueError(f"WRT1 opening/closing mismatch in cell {r['cell']}")
        if r["load"]:
            sham = cells[r["cell"] - 6]
            for contrast, value in (("contrast_clocks", "clocks"), ("contrast_count", "elapsed_count"),
                                    ("contrast_first_count", "first_count")):
                if r[contrast] != r[value] - sham[value]:
                    raise ValueError(f"WRT1 {contrast} mismatch in cell {r['cell']}")
            if packet["version"] >= 3:
                single = cells[r["cell"] % (32 * 6)]
                for contrast, value in (("sustained_clocks", "contrast_clocks"), ("sustained_count", "contrast_count")):
                    if r[contrast] != r[value] - single[value]:
                        raise ValueError(f"WRT1 {contrast} mismatch in cell {r['cell']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    if args.json:
        print(json.dumps(packet))
        return
    print(f"WRT1 selector {packet['profile']:#x}, {packet['complete']} visits, flags {packet['flags']:#x}")
    print("Issuer  Reads  Form        Slots  Phase  Tap   Clocks   Excess   Sustained   First excess (Count)")
    for row in packet["rows"]:
        if row["load"]:
            shape = "dependent" if row["dependent"] else "fixed"
            sustained = row["sustained_clocks"]
            tail = "--" if sustained is None else f"{sustained:+}"
            print(f"{row['issuer']:6} {row['length']:6}  {shape:10}  {row['slots']:4}  "
                  f"{row['phase']:5}  {int(row['observer']):3}  {row['clocks']:7}  "
                  f"{row['contrast_clocks']:+7}  {tail:>10}  {row['contrast_first_count']:+9}")


if __name__ == "__main__":
    main()
