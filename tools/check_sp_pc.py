#!/usr/bin/env python3
"""Decode #1508 SPC1 one-shot SP_PC, SP_STATUS and MI.SP observations."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_dma_break import DEVICE_FIELDS, PHASES, VI_FIELDS, delta, intersect, relative, subtract

HEADER = struct.Struct(">62I")
ROW = struct.Struct(">28I")
ENTRIES = (0x180, 0x760)
BREAK_CUTS = (0, 4, 6, 8, 10, 12, 14, 16, 24, 32, 96)
LOOP_CUTS = (0, 16, 48, 96)
TAPS = ((4, "pc"), (0, "status"), (2, "mi"))
STAMPS = ("early", "release_lo", "release_hi", "read_lo", "read_hi", "next", "value", "prior_lo", "prior_hi")
SETTLED = ("status", "settle_count", "terminal_pc", "raw_mi", "ack_mi", "mem", "dram", "rd_len", "wr_len",
           "word0", "word1", "guards")


def arm_order():
    return [(entry, dma | (2 if loop else 0), phase, slide, tap)
            for entry in ENTRIES for dma in (0, 1) for loop, cuts in ((False, BREAK_CUTS), (True, LOOP_CUTS))
            for slide in cuts for tap, _ in TAPS for phase in range(PHASES)]


def snapshot(values):
    return dict(devices=dict(zip(DEVICE_FIELDS, values[:10])), video=dict(zip(VI_FIELDS, values[10:24])),
                ri_refresh=values[24])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SPC1 header")
    h = HEADER.unpack_from(raw)
    magic, version, ready, planned, completed, failed, source, local, offer, stop, loop_break, phases = h[:12]
    order = arm_order()
    if ((magic, version, ready, offer, stop, loop_break, phases) != (0x53504331, 1, 1, 0x18, 0x1c, 0x2c, PHASES)
            or planned != 2 * len(order) or completed > planned or len(raw) != HEADER.size + planned * ROW.size):
        raise ValueError("Invalid SPC1 header or packet length")
    rows = []
    for index, record in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if index == completed:
            break
        visit, entry, mode, phase, slide, tap, flags = record[:7]
        if visit != index // len(order) or (entry, mode, phase, slide, tap) != order[min(index, planned - 1 - index)]:
            raise ValueError(f"Unexpected SPC1 arm at row {index}")
        stamp = dict(zip(STAMPS, record[7:16]))
        lo, hi = stamp["release_lo"], stamp["release_hi"]
        read_lo, read_hi = stamp["read_lo"], stamp["read_hi"]
        half = 3 - delta(lo, stamp["early"])
        close_half = delta(stamp["next"], read_hi)
        sampled = any(record[7:13])
        label = (2 * lo + half + 1) % PHASES if sampled and half in (0, 1) else None
        rows.append(dict(visit=visit, entry=entry, mode=mode, phase=phase, slide=slide, tap=dict(TAPS)[tap],
                         failed=flags, stamp=stamp, release_half=half if label is not None else None,
                         close_half=close_half if sampled and close_half <= 1 else None, launch_label=label,
                         aperture=relative(read_lo, read_hi, lo, hi) if sampled else None,
                         duration=delta(read_hi, read_lo) if sampled else None,
                         settled=dict(zip(SETTLED, record[16:]))))
    return dict(sha256=sha256(raw).hexdigest(), planned=planned, completed=completed, failed=failed,
                source=source, local=local, offer_offset=offer, break_offset=stop, loop_break_offset=loop_break,
                before=snapshot(h[12:37]), after=snapshot(h[37:62]), rows=rows)


def key(r, phase):
    return r["visit"], r["entry"], r["mode"], r[phase], r["slide"], r["tap"]


def summarize(packet):
    values = defaultdict(Counter)
    ranges = defaultdict(list)
    failures = Counter()
    cohorts = defaultdict(list)
    for r in packet["rows"]:
        axis = r["entry"], r["mode"], r["slide"], r["tap"]
        values[axis][f'{r["stamp"]["value"]:08x}'] += 1
        if r["aperture"]:
            ranges[axis].append(r["aperture"])
        if r["failed"]:
            failures[f'{r["failed"]:x}'] += 1
        if r["aperture"] and r["launch_label"] is not None:
            cohorts[(r["visit"], r["entry"], r["mode"], r["launch_label"])].append(r)

    edges = []
    for axis, rows in sorted(cohorts.items()):
        if axis[2] & 2:
            continue
        result = {}
        for tap, mask in (("status", 2), ("mi", 1)):
            low = [r["aperture"][0] for r in rows if r["tap"] == tap and not r["stamp"]["value"] & mask]
            high = [r["aperture"][1] for r in rows if r["tap"] == tap and r["stamp"]["value"] & mask]
            result[tap] = [max(low), min(high)] if low and high else None
        edges.append(dict(arm=axis, **result))
    groups = []
    for (entry, mode, slide, tap), counts in sorted(values.items()):
        observed = ranges[(entry, mode, slide, tap)]
        groups.append(dict(entry=entry, mode=mode, slide=slide, tap=tap, words=counts,
                           aperture=[min(a[0] for a in observed), max(a[1] for a in observed)] if observed else None))
    return dict(faults=failures, groups=groups, edges=edges)


def compare(packet, reference):
    earlier = defaultdict(list)
    for row in reference["rows"]:
        if row["aperture"] and row["launch_label"] is not None:
            earlier[key(row, "launch_label")].append(row)
    results = []
    for row in packet["rows"]:
        if not row["aperture"] or row["launch_label"] is None:
            continue
        for other in earlier[key(row, "launch_label")]:
            results.append(dict(arm=key(row, "phase"), reference_arm=key(other, "phase"),
                                values=[row["stamp"]["value"], other["stamp"]["value"]],
                                launch_labels=[row["launch_label"], other["launch_label"]],
                                intersection=intersect(row["aperture"], other["aperture"]),
                                duration_difference=row["duration"] - other["duration"],
                                aperture_difference=subtract(row["aperture"], other["aperture"])))
    return results


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check", action="store_true", help="Require all guest guards to pass")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    packet = decode(args.packet.read_bytes())
    analysis = summarize(packet)
    print(f'{packet["completed"]}/{packet["planned"]} visits; flags {packet["failed"]:#x}; {packet["sha256"]}')
    for row in analysis["groups"]:
        if row["tap"] != "pc":
            continue
        print(f'entry {row["entry"]:03x} mode {row["mode"]} slide {row["slide"]:2} '
              f'aperture {row["aperture"]} values {dict(row["words"])}')
    if args.json:
        comparisons = {str(path): compare(packet, decode(path.read_bytes())) for path in args.reference}
        args.json.write_text(json.dumps(dict(packet=packet, analysis=analysis, comparisons=comparisons), indent=2) + "\n")
    if args.check and (packet["completed"] != packet["planned"] or packet["failed"] or analysis["faults"]):
        cli.exit(1, "SPC1 functional guards failed\n")


if __name__ == "__main__":
    main()
