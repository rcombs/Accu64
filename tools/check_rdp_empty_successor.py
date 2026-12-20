#!/usr/bin/env python3
"""Decode independent EPS1 command-ownership observations and Count brackets."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


MAGIC = 0x45505331
HEADER = struct.Struct(">21I")
ROW = struct.Struct(">58I")
OBSERVER_ROW = struct.Struct(">54I")
SCOUT_ROW = struct.Struct(">51I")
TREATMENTS = ("fetch-low", "fetch-high", "fetch-nop", "pipe-low", "pipe-high", "pipe-nop", "idle-low", "idle-high")
PROBES = ("current", "status", "end", "mi", "last-pixel")
AGES = (0, 32, 128, 512, 1536, 3072)
COMPACT = ((0, 0), (1, 1), (2, 0), (3, 0), (3, 4), (6, 0))
STATUS = ((0x400, "start-valid"), (0x200, "end-valid"), (0x100, "dma-busy"),
          (0x80, "ready"), (0x40, "command-busy"), (0x20, "pipe-busy"), (8, "gclk"))


def elapsed(later, earlier):
    return (later - earlier + (1 << 31)) % (1 << 32) - (1 << 31)


def difference(later, earlier):
    return elapsed(later[0], earlier[1]), elapsed(later[1], earlier[0])


def tap(lo, value, hi):
    return dict(bracket=(lo, hi), value=value)


def acceptance(negative, previous, lo, hi):
    return dict(last_negative=negative, previous=previous, positive=(lo, hi))


def status_flags(value):
    return [name for bit, name in STATUS if value & bit]


def decode(raw):
    box = None
    if raw.startswith(b"ASMB"):
        box, raw = decode_mailbox(raw)
        if (box["status"], box["id"], box["raw_magic"]) != (0, 2483, "EPS1"):
            raise ValueError("Expected a published #2483 EPS1 mailbox")
    (magic, stride, profile, count, expected, flags, code, live, old, old_end, lower, higher,
     second_low, second_high, color, marker, vi_control, vi_h, vi_v, sp_before, sp_after) = HEADER.unpack_from(raw)
    frames = {frame.size: frame for frame in (ROW, OBSERVER_ROW, SCOUT_ROW)}
    if magic != MAGIC or stride not in frames or profile > 1 or count > expected or len(raw) != HEADER.size + stride * count:
        raise ValueError("Invalid EPS1 header or packet size")
    frame = frames[stride]
    if box is not None and box["parameter"] != profile:
        raise ValueError("EPS1 mailbox selection disagrees with the raw profile")
    if profile:
        forms = list(product(range(len(TREATMENTS)), range(len(PROBES)), AGES[:4] if frame == SCOUT_ROW else AGES))
        schedule = [(visit, *arm) for visit, matrix in enumerate((forms, reversed(forms))) for arm in matrix]
    else:
        schedule = [(0, arm, probe, 0) for arm, probe in COMPACT]
    if len(schedule) != expected:
        raise ValueError("Unexpected EPS1 schedule size")

    rows = []
    for values, settings in zip(frame.iter_unpack(raw[HEADER.size:]), schedule):
        visit, arm, probe, bad = values[:4]
        start, end, gate_target, b, b_end, c, port, age = values[4:12]
        if (visit, arm, probe) != settings[:3] or (not bad and age != settings[3]):
            raise ValueError("Unexpected EPS1 visit order")
        old_offer = values[12:14]
        gate, gate_status = tap(*values[14:17]), tap(*values[17:20])
        offer, sample = values[20:23], tap(*values[23:26])
        accept = acceptance(*values[26:30])
        second_offer, second_accept = values[30:33], acceptance(*values[33:37])
        accept_pixel = tap(*values[37:40]) if frame != SCOUT_ROW and probe == 4 else None
        finish = values[-18:] if frame == ROW else values[-14:]
        current, status, active_end, raw_at_accept = finish[:4]
        draw_done = tap(*finish[4:7]) if frame == ROW else None
        pre_irq = finish[7] if frame == ROW else raw_at_accept
        sync_offer = finish[-10:-8]
        sync_seen, irq, final_current, final_status, ack, after_ack, surface_hash, command_hash = finish[-8:]
        if not bad and (b not in (lower, higher) or c not in (0, second_low, second_high) or
                        (start and start != old) or end not in (old_end, old_end + 8)):
            raise ValueError("EPS1 addresses escaped their authored lists")
        accept_bracket = (accept["last_negative"] if accept["previous"] else offer[1], accept["positive"][1])
        if probe == 0:
            # The earlier one-shot CURRENT observation can tighten either edge.
            if sample["value"] == b_end:
                accept_bracket = offer[1], sample["bracket"][1]
            elif not accept["previous"]:
                accept_bracket = sample["bracket"][0], accept["positive"][1]
        second_bracket = (second_accept["last_negative"] if second_accept["previous"] else second_offer[1],
                          second_accept["positive"][1])
        rows.append(dict(visit=visit, treatment=TREATMENTS[arm], arm=arm, observer=PROBES[probe], age=age, flags=bad,
                         start=start, end=end, gate_target=gate_target, b=b, b_end=b_end, c=c, port=port,
                         old_offer=old_offer, gate=gate, gate_status=gate_status, offer=offer, sample=sample,
                         accept=accept, second_offer=second_offer, second_accept=second_accept, accept_pixel=accept_pixel,
                         current=current, status=status, active_end=active_end, raw_at_accept=raw_at_accept,
                         draw_done=draw_done, pre_irq=pre_irq,
                         sync_offer=sync_offer, sync_seen=sync_seen, irq=irq, final_current=final_current,
                         final_status=final_status, ack=ack, after_ack=after_ack, surface_hash=surface_hash,
                         command_hash=command_hash, gate_status_bits=status_flags(gate_status["value"]),
                         sample_status_bits=status_flags(sample["value"]) if probe == 1 else [],
                         status_bits=status_flags(status), offer_age=difference(sample["bracket"], offer[1:]),
                         accept_age=difference(accept_bracket, offer[1:]) if accept["positive"][1] else None,
                         second_age=difference(second_bracket, second_offer[1:]) if second_accept["positive"][1] else None,
                         irq_age=difference((sync_seen, sync_seen), sync_offer) if sync_seen else None))
    return dict(sha256=sha256(raw).hexdigest(), mailbox=box, profile=profile, count=count, expected=expected,
                flags=flags, code=code, live=live, old=old, old_end=old_end, lower=lower, higher=higher,
                second_low=second_low, second_high=second_high, color=color, marker=marker, vi_control=vi_control,
                vi_h=vi_h, vi_v=vi_v, sp_before=sp_before, sp_after=sp_after, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.raw:
        packet = decode(path.read_bytes())
        failed |= bool(packet["flags"]) or packet["count"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet)))
            continue
        print(f"{path}: {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        for r in packet["rows"]:
            if r["flags"]:
                print(r["visit"], r["treatment"], r["observer"], r["age"], hex(r["flags"]),
                      "gate", hex(r["gate"]["value"]), hex(r["gate_status"]["value"]),
                      "tap", hex(r["sample"]["value"]), "current", hex(r["current"]),
                      "status", hex(r["status"]), "end", hex(r["active_end"]), "irq", hex(r["pre_irq"]))
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
