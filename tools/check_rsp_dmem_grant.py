#!/usr/bin/env python3
"""Decode DLG1 one-shot CPU loads during the #1040 SP DMA train."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">13I")
ROW = Struct(">31I")
CUTS = (
    ("first-beat", 0x78, (16, 20, 24, 28, 32, 36, 42, 50, 64, 80)),
    ("handoff", 0, (216, 232, 248, 260, 272, 284, 296, 312, 328)),
    ("steady", 0x78, (2000, 2008, 2016, 2024, 2032, 2040, 2048, 2056, 2064, 2072, 2080)),
)
APERTURES = [(group, target, offset) for group, offset, targets in CUTS for target in targets]
MODES = ("no-dma", "isolated", "queued", "tagged")
OBSERVERS = ("progress", "unrelated", "payload", "cursor")
TAGS = {0xa85f0d20: "seed", 0x19c79300: "primary", 0x62efbd50: "successor-a", 0xd457f520: "successor-b"}
DMA_BUSY = 4
DMA_FULL = 8


def schedule():
    slots = [
        (a, m, o)
        for a, (group, _, _) in enumerate(APERTURES)
        for m in range(len(MODES))
        for o in range(len(OBSERVERS))
        if not (o == 3 and m < 2 or m == 3 and (group != "steady" or o < 2))
    ]
    return [(v, *s) for v, runs in enumerate((slots, reversed(slots))) for s in runs]


def elapsed(ticks, start):
    return (ticks - start) & 0xffffffff


def read(words, start):
    lo, value, hi = words
    return dict(open=elapsed(lo, start), close=elapsed(hi, start), value=value, duration=elapsed(hi, lo))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short DLG1 header")
    (magic, stride, count, flags, cpu_release, cpu_read, rsp_offer, *tail) = HEADER.unpack_from(raw)
    sources, video = tail[:3], tail[3:]
    expected = schedule()
    if (magic != 0x444c4731 or stride != ROW.size or count > len(expected) or
            len(raw) != HEADER.size + stride * count):
        raise ValueError("Invalid DLG1 packet layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if words[:4] != expected[index]:
            raise ValueError(f"Unexpected DLG1 visit {index}")
        visit, aperture, mode, observer, address, faults, ri0, ri1, start, released = words[:10]
        group, target, offset = APERTURES[aperture]
        before, demand, after = read(words[10:13], start), read(words[13:16], start), read(words[17:20], start)
        irq_low, irq_high, mi, ack, status, pc, mem, dram, rd_len, wr_len, left = words[20:]
        tag = TAGS.get(demand["value"] ^ (offset // 4)) if observer == 2 else None
        cursor = next(([a, demand["value"] - a] for a, span in zip(sources, (2048, 512, 512), strict=True)
                       if a <= demand["value"] <= a + span), None) if observer == 3 else None
        rows.append(dict(
            visit=visit, aperture=aperture, group=group, target=target, mode=MODES[mode],
            observer=OBSERVERS[observer], address=address, flags=faults, ri=[ri0, ri1],
            release=[0, elapsed(released, start)], stamp=start, before=before, demand=demand, after=after,
            cause=words[16], irq=[elapsed(irq_low, start), elapsed(irq_high, start)] if irq_high else None,
            mi=mi, ack=ack, status=status, pc=pc, mem=mem, dram=dram, rd_len=rd_len, wr_len=wr_len,
            remaining=left, tag=tag, cursor=cursor,
        ))
    return dict(sha256=sha256(raw).hexdigest(), count=count, expected=len(expected), flags=flags,
                cpu_release=cpu_release, cpu_read=cpu_read, rsp_offer=rsp_offer,
                sources=sources, video=video, rows=rows)


def check(packet):
    if packet["flags"] or packet["count"] != packet["expected"]:
        raise ValueError(f"Functional DLG1 failure: {packet['count']}/{packet['expected']}, "
                         f"flags {packet['flags']:#x}")
    if packet["sources"] != [0x279000, 0x27a000, 0x27a400] or packet["video"][0] & 3:
        raise ValueError("Unexpected source addresses or active VI")
    if packet["cpu_read"] % 32 != 4 or packet["rsp_offer"] != 0x53c:
        raise ValueError("Unexpected CPU or RSP issue slot")
    for r in packet["rows"]:
        b, d, a = r["before"], r["demand"], r["after"]
        if (r["flags"] or not 0 <= r["release"][1] <= b["open"] <= b["close"] <= d["open"]
                <= d["close"] <= a["open"] <= a["close"] or not r["irq"] or r["mi"] & 1 != 1 or r["ack"] & 1):
            raise ValueError(f"Bad DLG1 order, state, or ACK at {r}")


def contrasts(packet):
    """Signed comparisons retain the actual opening gap for each pair."""
    arms = defaultdict(dict)
    for r in packet["rows"]:
        arms[r["visit"], r["aperture"], r["observer"]][r["mode"]] = r
    ret = []
    for (visit, aperture, observer), modes in arms.items():
        for active, control in (("queued", "no-dma"), ("queued", "isolated"), ("tagged", "queued")):
            if not {active, control} <= modes.keys():
                continue
            a, b = modes[active]["demand"], modes[control]["demand"]
            ret.append(dict(visit=visit, aperture=aperture, observer=observer,
                            active=active, control=control, opening=[a["open"], b["open"]],
                            launch_delta=a["open"] - b["open"], duration_delta=a["duration"] - b["duration"],
                            ri=[modes[active]["ri"][0], modes[control]["ri"][0]]))
    return ret


def local_word_contrasts(packet):
    """Compare the progress load, untouched guard and payload at the same nominal cut."""
    runs = defaultdict(dict)
    for row in packet["rows"]:
        runs[row["visit"], row["aperture"], row["mode"]][row["observer"]] = row
    ret = []
    for (visit, aperture, mode), views in runs.items():
        if "unrelated" not in views:
            continue
        b = views["unrelated"]["demand"]
        for name in ("progress", "payload"):
            if name not in views:
                continue
            a = views[name]["demand"]
            ret.append(dict(visit=visit, aperture=aperture, mode=mode, observer=name,
                            opening=[a["open"], b["open"]],
                            launch_delta=a["open"] - b["open"],
                            duration_delta=a["duration"] - b["duration"]))
    return ret


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete setup, data, and interrupt checks")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        report["contrasts"] = contrasts(report)
        report["local_word_contrasts"] = local_word_contrasts(report)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
