#!/usr/bin/env python3
"""Decode FEP1 DPC FREEZE, read-return and restart apertures."""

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


HEADER = struct.Struct(">55I")
ROW = struct.Struct(">117I")
SCOUT_ROW = struct.Struct(">116I")
PROFILES = ("compact", "external", "pilot", "installed", "single-external", "single-installed")
CUTS = (0, 16, 32, 48, 72, 104, 160, 2048, 0, 8, 16, 32, 64, 128)
ORDERS = (("current", "status", "start", "end", "mi"),
          ("start", "status", "current", "end", "mi"),
          ("end", "status", "current", "start", "mi"))
AGES = (0, 64, 150, 500, 2048, 0, 128)
POSTED_AGES = (0, 150, 256, 500, 2048, 0, 128)
REGISTERS = ("start", "end", "current", "status", "mi")
DEVICES = ("vi", "horizontal", "vertical", "sp", "ai_len", "ai_status", "ri_mode", "ri_refresh", "mi_version")
TAGS = ((0x400, "start-valid"), (0x200, "end-valid"), (0x100, "dma-busy"), (0x80, "command-buffer-ready"),
        (0x40, "command-busy"), (0x20, "pipe-busy"), (2, "freeze"))


def elapsed(later, earlier):
    return (later - earlier + (1 << 31)) % (1 << 32) - (1 << 31)


def relative(endpoints, origin):
    return [elapsed(endpoint, origin) for endpoint in endpoints]


def pair_span(a, b):
    return (elapsed(b[0], a[1]), elapsed(b[1], a[0]))


def snapshot(values, order, age, origin, gate):
    clocks = values[::2]
    observed = dict(zip(ORDERS[order], values[1::2], strict=True))
    bracket = dict(zip(ORDERS[order], zip(clocks, clocks[1:]), strict=True))
    return dict(age=age, raw=observed, read=bracket, read_age={key: relative(value, origin) for key, value in bracket.items()},
                status_bits=[tag for bit, tag in TAGS if observed["status"] & bit],
                cursor_delta=observed["current"] - gate,
                first_latency=elapsed(clocks[1], clocks[0]), after_first=elapsed(clocks[-1], clocks[1]),
                span=elapsed(clocks[-1], clocks[0]))


def plateau(samples):
    """Find the first CURRENT at the plateau, confirmed through the last frozen read."""
    last = samples[4]["raw"]["current"]
    for i, snap in enumerate(samples[:5]):
        later = samples[i:5]
        if all(x["raw"]["current"] == last for x in later):
            return dict(index=i, current=last, first_current=snap["read_age"]["current"],
                        first_status=snap["read_age"]["status"], last_current=samples[4]["read_age"]["current"])
    return None


def pilot(values):
    address, scanned, nonzero, first_nonzero, lo, hi, *rest = values
    return dict(address=address, scanned=scanned, nonzero=nonzero, first_nonzero=first_nonzero,
                bracket=(lo, hi), counters=rest[:3], final=dict(zip(REGISTERS, rest[3:], strict=True)))


def decode(raw):
    box = None
    if raw[:4] == b"ASMB":
        box, raw = decode_mailbox(raw)
        if (box["id"], box["status"], box["raw_magic"]) != (2485, 0, "FEP1"):
            raise ValueError("Expected a published #2485 FEP1 mailbox")
    h = HEADER.unpack_from(raw)
    magic, profile, count, expected, stride, flags, ram, code, live = h[:9]
    frames = {frame.size: frame for frame in (ROW, SCOUT_ROW)}
    if magic != 0x46455031 or stride not in frames or profile >= len(PROFILES) or count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid FEP1 packet layout")
    frame = frames[stride]
    if box is not None and box["parameter"] != profile:
        raise ValueError("FEP1 selection and packet disagree")
    entry, exit = [dict(zip(DEVICES, h[i:i+9], strict=True)) for i in (9, 18)]
    pilots = [pilot(h[i:i+14]) for i in (27, 41)]
    if profile >= 4:
        arms = [(place, 0, 1, posted, cut) for place, posted, cut in product(range(2), range(2), range(len(CUTS)))]
        schedule = [(v, *arm) for v, order in enumerate((arms, reversed(arms))) for arm in order]
    elif profile in (1, 3):
        arms = list(product(range(2), range(2), range(2), range(2), range(3)))
        schedule = [(v, *arm) for v, order in enumerate((arms, reversed(arms))) for arm in order]
    elif profile == 0:
        schedule = [(0, 0, i // 2, 1 - i % 2, 0, 0) for i in range(4)]
    else:
        schedule = []
    if expected != len(schedule):
        raise ValueError("Unexpected FEP1 visit count")

    rows = []
    for row, settings in zip(frame.iter_unpack(raw[HEADER.size:]), schedule):
        visit, place, opening, freeze, posted, order, bad = row[:7]
        if (visit, place, opening, freeze, posted, order) != settings:
            raise ValueError("Unexpected FEP1 visit order")
        before, final = (dict(zip(REGISTERS, row[i:i+5], strict=True)) for i in (7, 12))
        w = row[17:]
        start, end, target, first, third, fourth, sink = w[:7]
        offer, gate, write, thaw = w[7:10], w[10:15], w[15:19], w[19:22]
        if profile >= 4:
            lo, current, hi = w[22:25]
            thaw_cut = order >= 8
            origin = thaw[2] if thaw_cut else write[3]
            if not bad and (end - start not in ((4096,) if place else (512, 640)) or target - start != 80 or
                            bool(start >= 0x800000) != (profile == 4)):
                raise ValueError("Single-read FEP1 escaped its range")
            rows.append(dict(visit=visit, place=place, posted=posted, cut=order, age=CUTS[order],
                             stage="thaw" if thaw_cut else "frozen", flags=bad,
                             start=start, end=end, target=target, before=before, final=final,
                             offer=offer, gate=gate, write=write, thaw=thaw,
                             read=relative((lo, hi), origin), current=current, cursor_delta=current - gate[1],
                             freeze_from_gate=pair_span((gate[0], gate[2]), (write[1], write[2]))))
            continue
        ages = POSTED_AGES if posted and frame == ROW else AGES
        samples = [snapshot(w[22+11*i:33+11*i], order, age, write[3] if i < 5 else thaw[2], gate[1])
                   for i, age in enumerate(ages)]
        if not bad and (end - start != 4096 or target - start != 80 * (opening + 1) or
                        bool(start >= 0x800000) != (profile == 1)):
            raise ValueError("FEP1 range escaped its selected geometry")
        first_start = samples[0]["read"][ORDERS[order][0]][0]
        rows.append(dict(visit=visit, place=place, opening=opening, freeze=freeze, posted=posted, order=ORDERS[order][0],
                         flags=bad, start=start, end=end, target=target, pointers=(first, third, fourth), sink=sink,
                         before=before, final=final, offer=offer, gate=gate, write=write, thaw=thaw, samples=samples,
                         freeze_to_first=elapsed(first_start, write[1]),
                         freeze_to_first_return=elapsed(samples[0]["read"][ORDERS[order][0]][1], write[1]),
                         first_after_sync=elapsed(first_start, write[3]),
                         prelude=elapsed(write[1], write[0]), issue_return=elapsed(write[2], write[1]),
                         sync_wait=elapsed(write[3], write[2]),
                         first_plateau=plateau(samples) if freeze else None))
    return dict(sha256=sha256(raw).hexdigest(), mailbox=box, profile=PROFILES[profile], count=count,
                expected=expected, flags=flags, ram=ram, code=code, live=live, entry=entry, exit=exit,
                pilots=pilots, rows=rows)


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
        print(f"{path}: {packet['profile']} {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        if packet["profile"].startswith("single"):
            for r in packet["rows"]:
                print(r["visit"], r["end"] - r["start"], r["posted"], r["stage"],
                      r["age"], tuple(r["read"]), r["current"] - r["start"], r["flags"])
            continue
        if packet["flags"]:
            for row in packet["rows"]:
                if row["flags"]:
                    print("first flagged visit", [row[key] for key in ("visit", "place", "opening", "freeze", "posted", "order")],
                          hex(row["flags"]), "gate", row["gate"], "samples",
                          [(s["cursor_delta"], hex(s["raw"]["status"])) for s in row["samples"]])
                    break
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
