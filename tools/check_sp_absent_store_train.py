#!/usr/bin/env python3
"""Decode #1494 STL1 matched SP instruction prefixes."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s85I")
ROW = Struct(">23I")
PATHS = ("sequential", "redirect")
SCHEDULES = ("adjacent", "split", "dependent")
CUTS = (2, 3, 4, 5, 7)
STORES = ("none", "seed", "first", "both")
SOURCES = ("dmem", "mapped", "absent")
COHORT = len(STORES) * len(SOURCES)
EXPECTED = len(PATHS) * len(SCHEDULES) * len(CUTS) * 6 * COHORT


def delta(n, base):
    return (n - base) & 0xffffffff


def case(cell):
    cell, source = divmod(cell, len(SOURCES))
    cell, stores = divmod(cell, len(STORES))
    cell, phase = divmod(cell, 6)
    cell, cut = divmod(cell, len(CUTS))
    path, schedule = divmod(cell, len(SCHEDULES))
    return PATHS[path], SCHEDULES[schedule], CUTS[cut], phase, STORES[stores], SOURCES[source]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated STL1 header")
    h = HEADER.unpack_from(data)
    magic, version, flags, expected, complete, ram, revision, size, _, profile = h[:10]
    if (magic != b"STL1" or version != 1 or profile not in (13, 14) or expected != EXPECTED
            or complete > expected or len(data) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid STL1 packet size or selection")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1494, profile, "STL1"):
        raise ValueError("STL1 mailbox selection mismatch")
    origin = h[82]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, bad = w[:2]
        if cell != (i if profile == 13 else EXPECTED - 1 - i):
            raise ValueError(f"Unexpected STL1 visit {i}")
        path, schedule, cut, phase, stores, source = case(cell)
        bank, stamps, body = w[2:5], w[5:11], w[11:13]
        ordered, load, returned, readback, alu, late, *guards, refresh = w[13:]
        half = delta(stamps[1], stamps[0]) - 1
        end_half = delta(stamps[4], stamps[3]) - 1
        if not bad and (half not in (0, 1) or end_half not in (0, 1)
                        or (2 * (delta(stamps[0], origin) % 3) + half) % 6 != phase):
            raise ValueError(f"Invalid STL1 opening {i}")
        rows.append(dict(cell=cell, flags=bad, path=path, schedule=schedule, cut=cut, phase=phase,
                         stores=stores, source=source, bank=bank, stamps=stamps, body=body,
                         ordered=ordered, load=load, returned=returned, readback=readback, alu=alu,
                         late=late, guards=guards, refresh=refresh, halves=(half, end_half),
                         age=(delta(stamps[0], bank[1]), delta(stamps[0], bank[0])),
                         clocks=2 * delta(stamps[3], stamps[0]) + end_half - half,
                         body_from_open=tuple(delta(t, stamps[0]) for t in body),
                         ordered_from_open=delta(ordered, stamps[0]), dependent_read=delta(returned, load)))
    return dict(version=version, profile=profile, flags=flags, count=complete, revision=revision,
                ram=ram, code_bytes=size, preflight=h[10:28], postflight=h[28:46],
                opening=h[46:64], closing=h[64:82], origin=origin, restored=h[83],
                mask=h[84:86], mailbox=mailbox, rows=rows)


def compare(rows):
    for i in range(0, len(rows), COHORT):
        group = rows[i:i + COHORT]
        if len(group) != COHORT or any(r["flags"] for r in group):
            continue
        arms = {(r["stores"], r["source"]): r["clocks"] for r in group}
        ages = [r["age"] for r in group]
        yield dict(zip(("path", "schedule", "cut", "phase"),
                       (group[0][k] for k in ("path", "schedule", "cut", "phase")), strict=True),
                   bank_match=max(a[0] for a in ages) <= min(a[1] for a in ages),
                   load_minus_dmem={s: {src: arms[s, src] - arms[s, "dmem"] for src in SOURCES[1:]}
                                    for s in STORES},
                   stores_minus_sham={src: {s: arms[s, src] - arms["none", src] for s in STORES[1:]}
                                      for src in SOURCES})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(compare(packet["rows"]))
    if args.check:
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"])
                or (mb and (mb["status"] or not passing_result(mb["result"])))
                or any(not c["bank_match"] for c in packet["contrasts"])):
            raise ValueError(f"STL1 qualification failed with flags {packet['flags']:#x}")
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
