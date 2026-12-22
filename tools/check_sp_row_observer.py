#!/usr/bin/env python3
"""Decode SOC1 fixed-cadence IRQ brackets and RSP BUSY-poll counts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 2537
HEADER = Struct(">24I")
ROW = Struct(">178I")
OBSERVERS = ("cause", "status", "cursor", "mi")
IP2 = 0x400


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short SOC1 header")
    (magic, version, argument, stride, complete, expected, flags, elapsed,
     origin, source, local, descriptor, mask, ri, control, h_start, v_start, h_sync,
     release_pc, tap_pc, cause_pc, rsp_offer, rsp_poll, first_slot) = HEADER.unpack_from(raw)
    if (magic != 0x534F4331 or version not in (1, 2) or stride != ROW.size or argument not in (0, 1, 2)
            or expected != (192 if argument or first_slot else 32) or complete > expected
            or len(raw) != HEADER.size + complete * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid SOC1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (order, phase, bank, padding, offset, observer, problems, ri_after,
         mi, ack, pc, polls, done, mem, dram, rd_len, wr_len, status, full, busy, errors, local_hash,
         edge0, edge1, ri_before, open0, open1, open2, initial, prime, release0, release1,
         count, _, *stamps) = row
        phases = (2, 4) if version == 2 else (0, 3)
        if order > 1 or phase not in phases or bank > 1 or padding not in (0, 4) or offset not in (0, 3, 6):
            raise ValueError("invalid SOC1 visit identity")
        if observer >= len(OBSERVERS) or count > 24:
            raise ValueError("invalid SOC1 sampler")
        slots = []
        for i in range(count):
            tap0, word, tap1, irq0, cause, irq1 = stamps[6 * i:6 * (i + 1)]
            slots.append(dict(tap=[tap0, word, tap1], cause=[irq0, cause, irq1],
                              tap_age=[delta(tap0, release0), delta(tap1, release0)],
                              cause_age=[delta(irq0, release0), delta(irq1, release0)]))
        irq = None
        if count and slots[-1]["cause"][1] & IP2:
            lo = delta(slots[-2]["cause"][0], release1) if count > 1 else 0
            irq = [lo, slots[-1]["cause_age"][1]]
        rows.append(dict(order=order, phase=phase, bank=bank, padding=padding, offset=offset,
                         observer=OBSERVERS[observer], flags=problems, ri=[ri_before, ri_after],
                         mi=mi, ack=ack, pc=pc, polls=polls, done=done, errors=errors, local_hash=local_hash,
                         terminal=dict(mem=mem, dram=dram, rd_len=rd_len, wr_len=wr_len,
                                       status=status, full=full, busy=busy),
                         edge=[edge0, edge1], opening=[open0, open1, open2], initial_cause=initial,
                         raw_phase=2 * (open2 % 3) + delta(open1, open0) - 1,
                         prime=prime, release=[release0, release1],
                         launch_age=[delta(release0, edge1), delta(release1, edge0)],
                         irq=irq, slots=slots))
    return dict(version=version, argument=argument, complete=complete, expected=expected, flags=flags, elapsed=elapsed,
                first_slot=first_slot or 64,
                origin=origin, source=source, local=local, descriptor=descriptor, saved_mask=mask, ri=ri,
                video=[control, h_start, v_start, h_sync],
                pcs=dict(release=release_pc, tap=tap_pc, cause=cause_pc, offer=rsp_offer, poll=rsp_poll),
                rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"SOC1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    offsets = (0, 3, 6) if packet["expected"] == 192 else (0,)
    phases = (2, 4) if packet["version"] == 2 else (0, 3) if packet["expected"] == 192 else (0,)
    arms = [(bank, pad, offset, observer) for bank in (0, 1) for pad in (0, 4)
            for offset in offsets for observer in OBSERVERS]
    orders = (1, 0) if packet["argument"] == 2 else (0, 1)
    sequence = ((phase, order, *arm) for phase in phases for order in orders
                for arm in (reversed(arms) if order else arms))
    for row, identity in zip(packet["rows"], sequence, strict=True):
        if ((row["phase"], row["order"], row["bank"], row["padding"], row["offset"], row["observer"]) != identity
                or row["flags"] or row["irq"] is None or row["errors"] or len(row["slots"]) < 2):
            raise ValueError(f"bad SOC1 visit {identity}")


def compare(left, right):
    lo = max(left["launch_age"][0], right["launch_age"][0])
    hi = min(left["launch_age"][1], right["launch_age"][1])
    slots = zip(left["slots"], right["slots"])
    taps, causes = [], []
    for a, b in slots:
        taps.append(a["tap_age"][0] - b["tap_age"][0])
        causes.append(a["cause_age"][0] - b["cause_age"][0])
    return dict(launch_intersection=[lo, hi] if lo <= hi else None,
                irq=[left["irq"][0] - right["irq"][1], left["irq"][1] - right["irq"][0]],
                polls=left["polls"] - right["polls"], tap_skew=taps, cause_skew=causes)


def contrasts(packet):
    rows = {(r["phase"], r["order"], r["bank"], r["padding"], r["offset"], r["observer"]): r
            for r in packet["rows"] if r["irq"] is not None}
    for key, row in rows.items():
        phase, order, bank, pad, offset, observer = key
        if observer != "cause":
            control = rows.get((phase, order, bank, pad, offset, "cause"))
            if control:
                yield dict(name=f"{observer}-minus-cause", phase=phase, order=order, bank=bank,
                           padding=pad, offset=offset, **compare(row, control))
        if bank:
            control = rows.get((phase, order, 0, pad, offset, observer))
            if control:
                yield dict(name="imem-minus-dmem", phase=phase, order=order, observer=observer,
                           padding=pad, offset=offset, **compare(row, control))
        if pad:
            control = rows.get((phase, order, bank, 0, offset, observer))
            if control:
                yield dict(name="padded-minus-tight", phase=phase, order=order, bank=bank,
                           observer=observer, offset=offset, **compare(row, control))
        if offset:
            control = rows.get((phase, order, bank, pad, 0, observer))
            if control:
                yield dict(name="offset-minus-zero", phase=phase, order=order, bank=bank,
                           padding=pad, observer=observer, offset=offset, **compare(row, control))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(contrasts(packet))
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
