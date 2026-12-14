#!/usr/bin/env python3
"""Decode IWA1 one-shot backing-word, BUSY, and cursor witnesses."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">24I")
ROW = Struct(">42I")
SEED = 0x5a5a5a5a
CUTS = (
    (0, 384, 432, 456, 464, 472, 480, 488, 496, 512, 560, 624,
     648, 656, 664, 672, 680, 688, 696, 704, 720, 736, 832),
    (0, 4, 8, 12, 16, 24, 32, 48, 72, 112, 152, 176,
     192, 200, 208, 216, 224, 232, 240, 248, 256, 272, 288),
)
OBSERVERS = ("first", "last", "busy", "cursor")


def schedule():
    slots = [(mode, cut, observer) for mode, cuts in enumerate(CUTS)
             for cut in range(len(cuts)) for observer in range(len(OBSERVERS))]
    return [(visit, *slot) for visit, visits in enumerate((slots, reversed(slots))) for slot in visits]


def age(tick, anchor):
    return (tick - anchor) & 0xffffffff


def bracket(words, anchor):
    return [age(tick, anchor) for tick in words]


def sample(lo, value, hi, anchor):
    return {"count": bracket((lo, hi), anchor), "value": value, "width": age(hi, lo)}


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short IWA1 header")
    (magic, stride, count, flags, cpu_tap, cpu_poll, sp_offer,
     source, end, successor, successor_end, wait_pc, stop_pc, *tail) = HEADER.unpack_from(raw)
    expected = schedule()
    if (magic != 0x49574131 or stride != ROW.size or count > len(expected) or
            len(raw) != HEADER.size + stride * count):
        raise ValueError("Invalid IWA1 packet layout")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if w[:4] != expected[index]:
            raise ValueError(f"Unexpected IWA1 row {index}")
        visit, idle, cut, observer, fault, address, target, ri0, ri1 = w[:9]
        origin = w[17]
        rel = w[20] if not idle else origin
        rows.append(dict(
            visit=visit, mode="idle" if idle else "queued", cut=cut, observer=OBSERVERS[observer],
            flags=fault, address=address, target=target, origin=origin, ri=[ri0, ri1],
            release=bracket(w[9:11], origin), stop=bracket(w[11:13], origin),
            stopped=dict(zip(("status", "cursor", "pc", "mi"), w[13:17], strict=True)),
            anchor=sample(*w[18:21], origin), previous_cursor=w[21],
            tap=sample(*w[22:25], rel), tap_from_release=sample(*w[22:25], origin),
            drain=bracket(w[25:27], origin),
            final=dict(zip(("status", "mem", "cursor", "mi", "pc"), w[27:32], strict=True)),
            initial_instruction=w[32], copied=w[33:38],
            replay=dict(zip(("value", "adjacent", "pc", "mi"), w[38:42], strict=True)),
        ))
    return dict(sha256=sha256(raw).hexdigest(), count=count, expected=len(expected), flags=flags,
                cpu_tap=cpu_tap, cpu_poll=cpu_poll, sp_offer=sp_offer, video=tail[:3], setup=tail[3:],
                source=source, end=end, successor=successor, successor_end=successor_end,
                wait_pc=wait_pc, stop_pc=stop_pc, rows=rows)


def check(report):
    if report["flags"] or report["count"] != report["expected"]:
        failures = [(r["visit"], r["mode"], r["cut"], r["observer"], r["flags"])
                    for r in report["rows"] if r["flags"]]
        raise ValueError(f"Functional IWA1 failure: {report['count']}/{report['expected']} "
                         f"flags {report['flags']:#x}, rows {failures[:12]}")
    if (report["successor_end"] - report["successor"] != 2048 or report["sp_offer"] != 0x560 or
            report["cpu_tap"] % 32 != 4 or report["video"][0] & 3):
        raise ValueError("Unexpected IWA1 geometry or phase")
    for r in report["rows"]:
        if (r["tap_from_release"]["count"][0] > r["tap_from_release"]["count"][1] or
                r["target"] != CUTS[r["mode"] == "idle"][r["cut"]] or r["replay"]["mi"] & 0x23):
            raise ValueError(f"Invalid IWA1 bracket or interrupt {r}")


def edges(report):
    """Bound a transition in each reciprocal sweep and retain late opposite samples."""
    groups = defaultdict(list)
    for r in report["rows"]:
        if r["observer"] == "cursor":
            continue
        no_change = r["tap"]["value"] & 4 if r["observer"] == "busy" else r["tap"]["value"] == SEED
        groups[r["visit"], r["mode"], r["observer"]].append((r["tap"]["count"], bool(no_change)))
    ret = []
    for (visit, mode, observer), rows in groups.items():
        before = [b for b, pending in rows if pending]
        after = [b for b, pending in rows if not pending]
        if mode == "idle" and observer == "busy" and before:
            first_busy = min(b[0] for b in before)
            after = [b for b in after if b[0] >= first_busy]
        first_visible = min(after, key=lambda b: b[1], default=[None, None])
        previous = [b for b in before if first_visible[0] is None or b[0] < first_visible[1]]
        last_old = max(previous, key=lambda b: b[0], default=[None, None])
        late_old = [b for b in before if first_visible[1] is not None and b[0] >= first_visible[1]]
        ret.append(dict(visit=visit, mode=mode, observer=observer,
                        edge=[last_old[0], first_visible[1]], last_old=last_old,
                        first_visible=first_visible, late_old=late_old))
    return ret


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.check:
            check(result)
        result["edges"] = edges(result)
        print(json.dumps(result, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
