#!/usr/bin/env python3
"""Decode #4011 absent-load and refresh-pause timing."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">20I")
ROW = Struct(">31I")
ID = 4011
PHASES, LOADS = 6, 3
VARIANTS = ("alu_adjacent", "alu_fourth", "branch_dependent", "branch_independent")
ROWS = 2 * PHASES * LOADS * len(VARIANTS)


def elapsed(opening, closing):
    counts = (closing[0] - opening[0]) & 0xFFFFFFFF
    return 2 * counts + closing[1] - closing[0] - (opening[1] - opening[0])


def contrasts(rows):
    samples = {(r["paused"], r["phase"], r["variant"], r["loads"]): r["cpu_clocks"]
               for r in rows if not r["flags"]}
    for paused in (0, 1):
        for phase in range(PHASES):
            times = [[samples.get((paused, phase, variant, loads)) for loads in range(LOADS)]
                     for variant in VARIANTS]
            for name, adj, spaced in (("alu", *times[:2]), ("branch", *times[2:])):
                if None in (*adj, *spaced):
                    continue
                a = [adj[1] - adj[0], adj[2] - adj[1]]
                b = [spaced[1] - spaced[0], spaced[2] - spaced[1]]
                yield dict(paused=paused, phase=phase, consumer=name, adjacent=adj, control=spaced,
                           adjacent_increments=a, control_increments=b,
                           adjacent_minus_control=[x-y for x, y in zip(adj, spaced)],
                           signed_excess=[x-y for x, y in zip(a, b)])


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, ID, "ALP1"):
            raise ValueError("Expected #4011 ALP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated ALP1 header")
    names = ("magic version parameter stride complete flags origin runner code address installed age "
             "ri_initial ri_final saved0 saved1 saved2 restored0 restored1 restored2").split()
    report = dict(zip(names, HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["stride"]) != (0x414C5031, 1, ROW.size) or
            report["parameter"] not in (1, 2) or report["complete"] > ROWS or
            len(raw) != HEADER.size + report["complete"] * ROW.size or
            (mailbox and mailbox["parameter"] != report["parameter"])):
        raise ValueError("Unexpected ALP1 layout or selection")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        phase, variant, loads, paused, flags = w[:5]
        cell = i if report["parameter"] == 1 else ROWS - 1 - i
        if (paused, phase, loads, variant) != (cell % 2, cell // 2 % PHASES,
                                               cell // (2 * PHASES) % LOADS,
                                               cell // (2 * PHASES * LOADS)):
            raise ValueError(f"Unexpected ALP1 schedule at row {i}")
        rows.append(dict(phase=phase, variant=VARIANTS[variant], loads=loads, paused=paused,
                         flags=flags, bank=w[5:7], before_window=w[7], ready=w[8], resume=w[9:11],
                         disable=(w[6], w[8]) if paused else None,
                         ri=w[11:14], mi_before=w[14:16], mi_after=w[16:18],
                         open=w[18:21], close=w[21:24], word=w[24:26], checksum=w[26],
                         gate=w[27], canaries=w[28:], cpu_clocks=elapsed(w[18:21], w[21:24])))
    enabled = {(r["phase"], r["variant"], r["loads"]): r["cpu_clocks"]
               for r in rows if not r["paused"] and not r["flags"]}
    for r in rows:
        key = r["phase"], r["variant"], r["loads"]
        if r["paused"] and not r["flags"] and key in enabled:
            r["paused_minus_enabled_clocks"] = r["cpu_clocks"] - enabled[key]
    report.update(mailbox=mailbox, rows=rows, contrasts=list(contrasts(rows)))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(p, indent=2))
    verdict = p["mailbox"]["result"] if p["mailbox"] else None
    return bool(args.check and (p["complete"] != ROWS or p["flags"] or any(r["flags"] for r in p["rows"])
                                or (verdict and (verdict[0] != 8 or not verdict[2] <= verdict[1] <= verdict[3]))))


if __name__ == "__main__":
    raise SystemExit(main())
