#!/usr/bin/env python3
"""Decode FWR1 register-read costs at a fixed-work BREAK."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 2540
HEADER = Struct(">24I")
ROW = Struct(">40I")
MODES = ("scalar", "busy", "address")
IP2 = 0x400


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short FWR1 header")
    (magic, version, argument, stride, count, expected, flags, elapsed, source, local, rows_per_dma,
     iterations, mask, initial_ri, control, h_start, v_start, h_sync,
     cpu_release, cpu_cause, entry, offer, read, cpu_phase) = HEADER.unpack_from(raw)
    if (magic != 0x46575231 or version not in (1, 2) or stride != ROW.size or argument not in (0, 1, 2)
            or expected != (864 if argument else 144) or count > expected
            or len(raw) != HEADER.size + count * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, argument))):
        raise ValueError("invalid FWR1 packet")
    rows = []
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (order, bank, width, phase, padding, observer, problems, work,
         edge0, edge1, ri0, ri1, open0, open1, open2, release0, release1,
         neg0, neg, neg1, pos0, pos, pos1, post0, post, post1, cause_polls,
         marker, busy, value, mi, ack, pc, status, mem, dram, rd, wr, errors, local_hash) = row
        if (order > 1 or bank > 1 or width not in (0, 8, 16)
                or phase > 11 or padding not in (2, 3) or observer >= len(MODES)):
            raise ValueError("invalid FWR1 visit identity")
        irq = None
        if pos & IP2:
            irq = [delta(neg0, release1) if cause_polls else 0, delta(pos1, release0)]
        rows.append(dict(order=order, bank=bank, width=width, phase=phase, padding=padding,
                         loop_padding=padding + (2 if version == 2 and not observer else 0),
                         observer=MODES[observer], flags=problems, work=work, edge=[edge0, edge1],
                         ri=[ri0, ri1], opening=[open0, open1, open2], release=[release0, release1],
                         launch=[delta(release0, edge1), delta(release1, edge0)],
                         negative=[neg0, neg, neg1], positive=[pos0, pos, pos1], irq=irq,
                         post_status=[post0, post, post1], cause_polls=cause_polls,
                         marker=marker, rsp_busy=busy, rsp_value=value, mi=mi, ack=ack,
                         terminal=dict(pc=pc, status=status, mem=mem, dram=dram, rd_len=rd, wr_len=wr),
                         errors=errors, local_hash=local_hash))
    return dict(version=version, argument=argument, complete=count, expected=expected, flags=flags, elapsed=elapsed,
                source=source, local=local, rows_per_dma=rows_per_dma, iterations=iterations,
                saved_mask=mask, ri=initial_ri, video=[control, h_start, v_start, h_sync],
                cpu=dict(release=cpu_release, cause=cpu_cause, phase=cpu_phase),
                rsp=dict(entry=entry, offer=offer, read=read), rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"FWR1 flags {packet['flags']:#x}, "
                         f"{packet['complete']}/{packet['expected']} visits")
    phases = range(12) if packet["argument"] else (0, 6)
    arms = [(b, p, d, w, s) for b in (0, 1) for p in phases for d in (2, 3)
            for w in (0, 8, 16) for s in MODES]
    orders = (1, 0) if packet["argument"] == 2 else (0, 1)
    sequence = ((order, *a) for order in orders for a in (reversed(arms) if order else arms))
    for row, ident in zip(packet["rows"], sequence, strict=True):
        if ((row["order"], row["bank"], row["phase"], row["padding"], row["width"], row["observer"]) != ident
                or row["flags"] or row["irq"] is None or row["errors"] or row["work"] != packet["iterations"]):
            raise ValueError(f"bad FWR1 visit {ident}")


def contrasts(packet):
    rows = {(r["order"], r["bank"], r["phase"], r["padding"], r["width"], r["observer"]): r
            for r in packet["rows"] if r["irq"] is not None}

    def compare(name, keys):
        group = [rows.get(k) for k, _ in keys]
        if any(r is None for r in group):
            return
        lo = max(r["launch"][0] for r in group)
        hi = min(r["launch"][1] for r in group)
        start, end = 0, 0
        for row, (_, sign) in zip(group, keys):
            i, j = row["irq"]
            start += i if sign > 0 else -j
            end += j if sign > 0 else -i
        return dict(name=name, order=keys[0][0][0], phase=keys[0][0][2],
                    terms=[list(k[1:2] + k[3:]) + [sign] for k, sign in keys],
                    launch_intersection=[lo, hi] if lo <= hi else None, irq=[start, end])

    for k in rows:
        order, bank, phase, pad, width, observer = k
        t = (order, bank, phase, pad)
        pairs = []
        if width:
            pairs.append(("dma-minus-dry", [(t + (0, observer), -1)]))
        if observer != "scalar":
            pairs.append(("register-minus-scalar", [(t + (width, "scalar"), -1)]))
            if width:
                pairs.append(("dma-register-interaction", [
                    (t + (width, "scalar"), -1), (t + (0, observer), -1), (t + (0, "scalar"), 1)]))
        if observer == "address":
            pairs.append(("address-minus-busy", [(t + (width, "busy"), -1)]))
        if pad == 3:
            pairs.append(("pad-three-minus-two", [((order, bank, phase, 2, width, observer), -1)]))
        if bank:
            pairs.append(("imem-minus-dmem", [((order, 0, phase, pad, width, observer), -1)]))
        for name, controls in pairs:
            result = compare(name, [(k, 1), *controls])
            if result:
                yield result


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
