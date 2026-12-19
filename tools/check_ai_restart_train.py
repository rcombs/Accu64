#!/usr/bin/env python3
"""Decode ART1 and compare accepted offer, LEN step and divider apertures."""

import argparse
import json
from pathlib import Path
from struct import iter_unpack


MAGIC = 0x41525431
RUNS = 20
FIELDS = 18
OFFERS = 15
CUTS = 4
REWRITES = 8
COUNT_HZ = 46_875_000
DAC_HZ = 48_681_812
PERIOD = 1522 * COUNT_HZ / DAC_HZ
STREAM_POSITIONS = (32, 1920, 15168, 29952)


def difference(end, start):
    """Signed CP0 Count subtraction, including counter rollover."""
    return ((end - start + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def interval(end, start):
    return difference(end[0], start[1]), difference(end[1], start[0])


def decode(data):
    if len(data) != 32 * 4 + RUNS * 3092 + REWRITES * 108:
        raise ValueError(f"unexpected ART1 packet size {len(data)}")
    words = (value for value, in iter_unpack(">I", data))

    def take(count):
        return [next(words) for _ in range(count)]

    def record(*keys):
        return dict(zip(keys, take(len(keys)), strict=True))

    def reading():
        return record("lo", "hi", "status", "len", "confirmed", "beam", "mi")

    def pair():
        return record("lo", "status", "middle", "confirmed", "hi")

    def offer():
        result = record("field", "address", "bytes", "due")
        result["before"], result["after"] = reading(), reading()
        result["divider"] = pair()
        result["store"] = take(2)
        result["first_length"], result["length_close"], result["beam"] = take(3)
        return result

    def irq():
        result = {"edge": take(2), "ack": take(2), "service": reading()}
        result["pending_after"], = take(1)
        return result

    def cut():
        result = record("descriptor", "remaining")
        result["previous"], result["next"] = take(2), take(2)
        result["length"], = take(1)
        result["after"] = reading()
        return result

    report = record("magic", "version", "ready", "failed", "complete", "runs", "guard_errors",
                    "code", "dacrate", "bitrate")
    if (report["magic"], report["version"], report["runs"]) != (MAGIC, 1, RUNS):
        raise ValueError("unexpected ART1 header")
    report["vi"], report["peer_before"], report["peer_after"] = take(14), take(4), take(4)
    report["rows"] = []
    for index in range(RUNS):
        row = record("mode", "offset", "failed", "epoch", "offered", "irqs", "fields", "cuts", "bytes")
        row["visit"] = index // 10
        row["retrace"] = [take(2) for _ in range(FIELDS)][:row["fields"]]
        row["beam"] = take(FIELDS)[:row["fields"]]
        row["primer"], row["primer_irq"] = offer(), irq()
        row["primer_drain"], row["drain"] = reading(), reading()
        row["offer"] = [offer() for _ in range(OFFERS)]
        row["promotion"] = [irq() for _ in range(OFFERS)]
        row["edge"] = [cut() for _ in range(CUTS)]
        report["rows"].append(row)
    report["rewrite"] = []
    for _ in range(REWRITES):
        row = record("write", "offset", "due", "beam", "pending", "failed")
        row["field"], row["before"], row["store"], row["after"] = take(2), pair(), take(2), pair()
        row["final"] = reading()
        report["rewrite"].append(row)
    return report


def next_wrap(status, window, reference):
    """Project a nearby countdown zero using the raw AIS2 STATUS field."""
    count = status & 0xFFFF
    if not 0 <= count < 1522:
        return None
    ticks = count * COUNT_HZ / (2 * DAC_HZ)
    return tuple(round(difference(stamp, reference) + ticks, 2) for stamp in window)


def has_counter(pair):
    a, b = (pair[key] & 0xFFFF for key in ("status", "confirmed"))
    return a < 1522 and b < 1522 and a != b


def divider_phase(edge, wrap):
    """Express an edge relative to the projected countdown wrap."""
    half = PERIOD / 2
    lo, hi = edge[0] - wrap[1], edge[1] - wrap[0]
    base = ((lo + hi) / 2 // half) * half
    return [round(lo - base, 2), round(hi - base, 2)]


def summarize(report):
    runs = []
    for row in report["rows"]:
        first = row["offer"][0]
        store = first["store"]
        start = row["epoch"]
        p = first["divider"]
        status_windows = [[p["lo"], p["middle"]], [p["middle"], p["hi"]]]
        to_wrap = ([next_wrap(p[key], window, store[0])
                    for key, window in zip(("status", "confirmed"), status_windows)]
                   if has_counter(p) else None)
        first_edge = row["edge"][0]
        first_cut = (first_edge["previous"][0], first_edge["next"][1]) if any(first_edge["previous"]) else None
        edges = []
        for index, cut in enumerate(row["edge"][:row["cuts"]]):
            if not any(cut["previous"]):
                edges.append(dict(position=STREAM_POSITIONS[index], remaining=cut["remaining"],
                                  returned=cut["length"], missing_old=True))
                continue
            edge = (cut["previous"][0], cut["next"][1])
            promotion = row["promotion"][cut["descriptor"]]["edge"]
            since_first = interval(edge, first_cut) if first_cut else None
            since_offer = interval(edge, store)
            ideal = (STREAM_POSITIONS[index] - STREAM_POSITIONS[0]) * PERIOD / 4
            edges.append(dict(position=STREAM_POSITIONS[index], remaining=cut["remaining"],
                              returned=cut["length"], since_offer=since_offer,
                              since_promotion=interval(edge, [start + x for x in promotion]),
                              since_first=since_first, width=difference(edge[1], edge[0]),
                              phase_from_countdown=divider_phase(since_offer, to_wrap[1]) if to_wrap else None,
                              residual=[round(point - ideal, 2) for point in since_first] if since_first else None))
        runs.append(dict(visit=row["visit"], mode=row["mode"], offset=row["offset"], failed=row["failed"],
                         offered=row["offered"], irqs=row["irqs"], first_length=first["first_length"],
                         restart_delay=interval(store, [start + x for x in row["retrace"][1]])
                         if row["offered"] else None,
                         restart_beam=first["beam"], edges=edges,
                         restart_countdown=[p["status"] & 0xFFFF, p["confirmed"] & 0xFFFF],
                         to_wrap=to_wrap))

    rewrites = []
    for row in report["rewrite"]:
        before, after = row["before"], row["after"]
        reference = row["store"][0]
        a = next_wrap(before["confirmed"], [before["middle"], before["hi"]], reference) if has_counter(before) else None
        b = next_wrap(after["status"], [after["lo"], after["middle"]], reference) if has_counter(after) else None
        shift = None
        if a and b:
            shift = [b[0] - a[1], b[1] - a[0]]
            half = PERIOD / 2
            wraps = round(sum(shift) / (2 * half))
            shift = [round(point - wraps * half, 2) for point in shift]
        rewrites.append(dict(write=row["write"], offset=row["offset"], failed=row["failed"],
                             old=before["confirmed"] & 0xFFFF, new=after["status"] & 0xFFFF,
                             predicted_wrap_shift=shift))

    comparisons = []
    for row in runs:
        if row["mode"] or row["failed"]:
            continue
        other, = (item for item in runs if item["mode"] and item["visit"] == row["visit"]
                  and item["offset"] == row["offset"])
        if not other["failed"]:
            comparisons.append(dict(
                visit=row["visit"], offset=row["offset"],
                grouped_minus_separate_from_first=[
                    interval(a["since_first"], b["since_first"])
                    for a, b in zip(other["edges"][1:], row["edges"][1:])]))
    return dict(complete=report["complete"], expected=RUNS, flags=report["failed"],
                guard_errors=report["guard_errors"], period_count=PERIOD, runs=runs,
                rewrites=rewrites, comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a passing guest result")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except ValueError as error:
        parser.error(str(error))
    if args.check and (report["ready"], report["complete"], report["failed"]) != (1, RUNS, 0):
        parser.exit(1, f"ART1 guest flags {report['failed']:#x}, completed {report['complete']}/{RUNS}\n")
    print(json.dumps(summarize(report) if args.summary else report, indent=2))


if __name__ == "__main__":
    main()
