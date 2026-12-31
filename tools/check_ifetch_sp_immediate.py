#!/usr/bin/env python3
"""Decode SLI1 SP-local store crossover packets and matched Count cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

ID = 4086
HEADER = Struct(">4s22I")
ROW = Struct(">61I")
STORES = ("register", "independent", "dependent")
TIMING = 128
CUTS = ("clocks", "entry_count", "run_count", "drain_count", "return_count")


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(raw):
    raw = unwrap(raw, ID)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    magic, version, profile, flags, groups, elapsed, *_, ident, pc, origin, count, expected, stride, ri = HEADER.unpack_from(raw)
    compact = profile in (0, 3)
    if (magic != b"SLI1" or version != 1 or ident != ID or profile not in (0, 1, 2, 3) or
            groups != 1 or stride != ROW.size or expected != (144 if compact else 576) or
            count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid SLI1 header or packet size")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ident, profile, 0):
        raise ValueError("SLI1 mailbox selection differs from its packet")
    rows = []
    for step, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        arm, trips, source, phase, age, bad = w[:6]
        separation, lead, load, source_end, dest_end, clocks = w[45:51]
        index = expected - 1 - step if profile == 2 else step
        if (arm, load, separation, lead, trips, phase) != (
                index % 3, index // 3 % 2, index // 6 % 2, 2 * (index // 12 % 2),
                1 << (index // 24 % (3 if compact else 4)),
                3 * (index // 72) if compact else index // 96):
            raise ValueError(f"unexpected SLI1 visit at {step}")
        opened, closed = w[6:9], w[9:12]
        entry, terminal, drain, value, want = w[12:17]
        bank = tuple(w[i:i + 3] for i in range(27, 42, 3))
        row = dict(arm=STORES[arm], load=bool(load), separation=separation, tap_lead=lead,
                   trips=trips, phase=phase, flags=bad, source=source, launch_age=age,
                   open=opened, close=closed, entry=entry, terminal=terminal, drain=drain,
                   value=value, expected_value=want, sp=w[17:19], pi=w[19:21],
                   mi=w[21:23], ri=w[23:25], cause=w[25:27], bank=bank,
                   period_q8_count=w[42:44], last_bank_ordinal=w[44], source_end=source_end,
                   dest_end=dest_end, clocks=clocks, dest=w[51:])
        if not bad & ~TIMING:
            a, c = delta(opened[1], opened[0]), delta(closed[1], closed[0])
            if (a not in (1, 2) or c not in (1, 2) or delta(opened[2], opened[0]) != 4 or
                    delta(closed[2], closed[0]) != 3 or 2 * (delta(opened[2], origin) % 3) + a - 1 != phase or
                    2 * delta(closed[0], opened[2]) + c - a != clocks):
                raise ValueError(f"invalid SLI1 Count brackets at visit {step}")
            row.update(entry_count=delta(entry, opened[2]), run_count=delta(terminal, entry),
                       drain_count=delta(drain, terminal), return_count=delta(closed[0], drain),
                       bank_age=[delta(opened[2], bank[3][1]), delta(opened[2], bank[3][0])])
        rows.append(row)
    return dict(id=ident, profile=profile, pc=pc, flags=flags, elapsed_count=elapsed,
                count=count, expected=expected, origin=origin, ri=ri, mailbox=mailbox, rows=rows)


def summarize(packet):
    rows = {(r["load"], r["arm"], r["separation"], r["tap_lead"], r["trips"], r["phase"]): r
            for r in packet["rows"] if "run_count" in r}
    contrasts = []
    for key, row in rows.items():
        load, arm, slot, lead, trips, phase = key
        controls = (
            ("load-minus-alu", (False, arm, slot, lead, trips, phase)) if load else None,
            ("store-minus-register", (load, "register", slot, lead, trips, phase)) if arm != "register" else None,
            ("dependent-minus-independent", (load, "independent", slot, lead, trips, phase)) if arm == "dependent" else None,
            ("separated-minus-immediate", (load, arm, 0, lead, trips, phase)) if slot else None,
            ("early-minus-adjacent-tap", (load, arm, slot, 0, trips, phase)) if lead else None,
        )
        for control in controls:
            if control and (peer := rows.get(control[1])) is not None:
                contrasts.append(dict(kind=control[0], load=load, arm=arm, separation=slot,
                                      tap_lead=lead, trips=trips, phase=phase,
                                      delta={cut: row[cut] - peer[cut] for cut in CUTS}))
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--contrasts", action="store_true")
    args = parser.parse_args()
    packets = [decode(path.read_bytes()) for path in args.packets]
    if args.contrasts:
        for packet in packets:
            packet["contrasts"] = summarize(packet)
    print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
