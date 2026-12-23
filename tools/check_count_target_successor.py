#!/usr/bin/env python3
"""Decode CTS1 and CTS2 delay-slot, landing and successor-line Count stamps."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s18I")
ROW = Struct(">39I")
ORIGIN = Struct(">2I")
OFFSETS = (16, 24, 28)
PLANS = list(product(OFFSETS, range(2), range(2), range(4)))
PHASE_PLANS = list(product(OFFSETS[1:], (0,), range(6), range(4)))
NAMES = ("hot-hot", "cold-hot", "hot-cold", "cold-cold")
METRICS = ("slot_from_open", "delayed_from_open", "consumer_from_open",
           "consumer_minus_delayed", "cross_from_open", "close_from_open",
           "close_minus_cross", "cycles")


def difference(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2465 or mailbox["status"] or mailbox["raw_magic"] not in ("CTS1", "CTS2"):
            raise ValueError("Expected a #2465 CTS1 or CTS2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CTS header")
    h = HEADER.unpack_from(raw)
    phased = h[0] == b"CTS2"
    plan = PHASE_PLANS if phased else PLANS
    if h[0] not in (b"CTS1", b"CTS2") or h[1:3] != (1, 2 * len(plan)) or h[5] != ROW.size:
        raise ValueError("Unsupported CTS packet")
    end = HEADER.size + h[3] * ROW.size
    if h[3] > h[2] or len(raw) != end + (ORIGIN.size if phased else 0):
        raise ValueError("Incorrect CTS packet length")
    origin, profile = ORIGIN.unpack_from(raw, end) if phased else (None, 0)
    if (phased and profile not in (1, 2)) or (mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected CTS profile")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:end])):
        visit, offset, consumer, half, state, flags, cycles, ri_before, ri_after = w[:9]
        want_visit, arm = divmod(i, len(plan))
        if bool(want_visit) != (profile == 2):
            arm = len(plan) - 1 - arm
        want_offset, want_consumer, phase, want_state = plan[arm]
        if (visit, offset, consumer, half, state) != (want_visit, want_offset, want_consumer, phase % 2, want_state):
            raise ValueError(f"Unexpected CTS visit at row {i}")
        stamps = w[25:31]
        slot, immediate, delayed, cross, lo, hi, anchor, done = w[31:]
        start, close = stamps[2:4]
        age = (difference(start, hi), difference(start, lo)) if anchor else None
        rows.append(dict(visit=visit, offset=offset, consumer=consumer, half=half, state=state,
                         flags=flags, cycles=cycles, ri_before=ri_before, ri_after=ri_after,
                         pre_tags=w[9:16], post_tags=w[16:23], saved_tags=w[23:25],
                         stamps=stamps, slot=slot, immediate=immediate, delayed=delayed, cross=cross,
                         edge=(lo, hi), age=age,
                         done=bool(done), slot_from_open=difference(slot, start),
                         delayed_from_open=difference(delayed, start), cross_from_open=difference(cross, start),
                         consumer_from_open=difference(immediate, start) if consumer == 0 else None,
                         consumer_minus_delayed=difference(immediate, delayed) if consumer == 0 else None,
                         close_from_open=difference(close, start), close_minus_cross=difference(close, cross)))
        if phased:
            measured_half = difference(stamps[1], stamps[0]) - 1
            elapsed = (start - origin) & 0xffffffff
            # The hot JR follows the opening stamp by one CPU clock. The
            # refresh brackets have Count precision, with the edge half unknown.
            jr_age = ((2 * age[0] + measured_half, 2 * age[1] + measured_half + 1)
                      if age and measured_half in (0, 1) else None)
            rows[-1].update(phase=phase, measured_half=measured_half, measured_phase=2 * (elapsed % 3) + measured_half,
                            jr_age_cpu_clocks=jr_age)
    addresses = dict(zip(("runner", "jump", "target", "successor", "stack", "alias", "sham"), h[7:14], strict=True))
    return dict(mailbox=mailbox, expected=h[2], complete=h[3], flags=h[4], elapsed_count=h[6], **addresses,
                profile=profile, phase_origin=origin,
                vi_control=h[14], h_start=h[15], v_start=h[16], devices=h[17:19], rows=rows)


def signed(packet):
    groups = {}
    for r in packet["rows"]:
        if r["done"]:
            key = (r["visit"], r["offset"], r["consumer"], r.get("phase", r["half"]))
            groups.setdefault(key, {})[r["state"]] = r
    contrasts = []
    for (visit, offset, consumer, phase), group in groups.items():
        for old, new in ((0, 1), (0, 2), (1, 3), (2, 3), (0, 3)):
            if old not in group or new not in group:
                continue
            before, after = group[old], group[new]
            overlap = None
            if before["age"] and after["age"]:
                lo, hi = max(before["age"][0], after["age"][0]), min(before["age"][1], after["age"][1])
                if lo <= hi:
                    overlap = (lo, hi)
            identity = {"phase": phase} if packet["profile"] else {}
            contrasts.append(dict(visit=visit, offset=offset, consumer=consumer, half=phase % 2, **identity,
                                  contrast=f"{NAMES[new]} minus {NAMES[old]}", age_overlap=overlap,
                                  **{k: after[k] - before[k] for k in METRICS if after[k] is not None}))
    return contrasts


def readout(packet):
    print(f"  {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    if packet["profile"]:
        print("  order target phase state             cycles   immediate  delayed  crossing  bypass (Count)")
        for r in packet["rows"]:
            print(f"  {r['visit']:5} +{r['offset']:02} {r['phase']:5} {NAMES[r['state']]:9} "
                  f"{r['cycles']:12} {r['consumer_from_open']:11} {r['delayed_from_open']:8} "
                  f"{r['cross_from_open']:9} {r['consumer_minus_delayed']:7}")
        return
    for offset, consumer, state in product(OFFSETS, range(2), range(4)):
        arm = [r for r in packet["rows"] if r["done"] and
               (r["offset"], r["consumer"], r["state"]) == (offset, consumer, state)]
        if arm:
            spans = "  ".join(f"{min(r[k] for r in arm)}..{max(r[k] for r in arm)}" for k in
                              ("slot_from_open", "cross_from_open", "close_from_open", "cycles"))
            print(f"  +{offset:02} {'copy' if consumer == 0 else 'load'} {NAMES[state]:9} "
                  f"{spans}  (slot, cross, close Count, enclosing CPU clocks)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(path=str(path), **p, signed=signed(p))))
        else:
            print(path)
            readout(p)


if __name__ == "__main__":
    main()
