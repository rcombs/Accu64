#!/usr/bin/env python3
"""Decode #1516 RSP deadline taps and compare phase-matched CPU workloads."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">8I")
ROW = struct.Struct(">41I")
MODES = ("compute", "hot-load", "refill", "sparse-mi")
EVENTS = ("sig0", "mi-sp")
EARLY = (0, 128, 512, 4096, 16384)
OFFSETS = (-2048, -512, -128, -48, -24, -8, 0, 8, 16, 24, 40, 64, 128, 512, 2048)
PHASES = (256, 384)
GROUPS = len(PHASES) * len(EVENTS) * len(MODES)


def delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(stamp, base):
    return [delta(stamp[0], base[1]), delta(stamp[1], base[0])]


def decode(packet):
    magic, version, count, failed, code, ring, imem, iterations = HEADER.unpack_from(packet)
    early = EARLY if version == 2 else ()
    apertures = len(early) + len(OFFSETS)
    span = GROUPS * apertures
    if magic != 0x52534631 or version not in (1, 2) or len(packet) != HEADER.size + count * ROW.size or count > 2 * span:
        raise ValueError("Invalid #1516 packet")
    rows = []
    for seq, row in enumerate(ROW.iter_unpack(packet[HEADER.size:])):
        visit, mode, event, phase, target, errors = row[:6]
        rank = seq if not visit else 2 * span - 1 - seq
        expected = (seq // span, rank % 4, rank // 4 % 2, PHASES[rank // (8 * apertures)])
        nominal = (event + 1) * iterations * 3
        index = rank // 8 % apertures
        expected_target = early[index] if index < len(early) else nominal + OFFSETS[index - len(early)]
        if (visit, mode, event, phase) != expected or target != expected_target:
            raise ValueError(f"Invalid #1516 visit {seq}")
        edge = list(row[6:8])
        stopped = row[8]
        release = list(row[9:11])
        tap = list(row[11:13])
        value, blocks, checksum, polls, poll_bits = row[13:18]
        rows.append(dict(
            sequence=seq, visit=visit, mode=MODES[mode], event=EVENTS[event], phase=phase,
            target=target, error=errors, edge=edge, vi_stop=stopped, release=release, tap=tap,
            release_aperture=relative(release, edge), tap_age=relative(tap, release),
            seen=bool(value & (0x80 if not event else 1)), value=value, blocks=blocks,
            checksum=checksum, sparse_polls=polls, sparse_bits=poll_bits,
            before_sp=row[18], before_mi=row[19], before_dma=list(row[20:24]),
            completion_poll=list(row[24:26]), final_sp=row[26], final_mi=row[27], final_dma=list(row[28:32]),
            pc=row[32], dmem=list(row[33:36]), ack=list(row[36:38]), ack_mi=row[38],
            dpc_before=row[39], dpc_after=row[40],
        ))
    return dict(sha256=sha256(packet).hexdigest(), version=version, count=count, expected=2 * span,
                failed=failed, code=code, ring=ring,
                imem=imem, iterations=iterations, rows=rows)


def intersection(intervals):
    lo = max(i[0] for i in intervals)
    hi = min(i[1] for i in intervals)
    return [lo, hi] if lo <= hi else None


def observations(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        if row["tap"] == [0, 0]:
            continue
        key = row["visit"], row["phase"], row["event"], row["mode"]
        groups[key].append(row)

    brackets = {}
    controls = []
    for key, rows in groups.items():
        # Each tap is a fresh launch. Keep the complete negative and positive
        # brackets for the two closest witnesses, including physical spread.
        quiet = [r for r in rows if not r["seen"]]
        active = [r for r in rows if r["seen"]]
        last = max(quiet, key=lambda r: r["tap_age"][0], default=None)
        first = min(active, key=lambda r: r["tap_age"][1], default=None)
        bounds = [last["tap_age"][0] if last else None, first["tap_age"][1] if first else None]
        record = dict(visit=key[0], phase=key[1], event=key[2], mode=key[3], event_bounds=bounds,
                      release_aperture=intersection([r["release_aperture"] for r in rows]),
                      last_clear=last, first_set=first)
        brackets[key] = record
        compute = groups.get((*key[:3], "compute"))
        if key[3] == "compute" or not compute:
            continue
        by_target = {r["target"]: r for r in compute}
        for row in rows:
            control = by_target.get(row["target"])
            if control and intersection([control["release_aperture"], row["release_aperture"]]):
                cut = intersection([control["tap_age"], row["tap_age"]])
                if cut is not None:
                    controls.append(dict(control=control["sequence"], sample=row["sequence"],
                                         common_tap_age=cut, blocks_minus_compute=row["blocks"] - control["blocks"]))
    signed = []
    for key, pair in brackets.items():
        if key[3] == "compute":
            continue
        control = brackets.get((*key[:3], "compute"))
        if not control or not control["release_aperture"] or not pair["release_aperture"]:
            continue
        phase = intersection([control["release_aperture"], pair["release_aperture"]])
        if phase is None or any(x is None for x in control["event_bounds"] + pair["event_bounds"]):
            continue
        signed.append(dict(visit=key[0], phase=key[1], event=key[2], mode=key[3], release_aperture=phase,
                           minus_compute=relative(pair["event_bounds"], control["event_bounds"])))
    return dict(brackets=list(brackets.values()), minus_compute=signed, matched_progress=controls)


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("packets", type=Path, nargs="+")
    args.add_argument("--summary", action="store_true")
    args.add_argument("--allow-failures", action="store_true")
    options = args.parse_args()
    reports = []
    for packet in options.packets:
        report = decode(packet.read_bytes())
        report.update(observations(report))
        if options.summary:
            del report["rows"]
            del report["matched_progress"]
            for row in report["brackets"]:
                for label in ("first_set", "last_clear"):
                    if row[label]:
                        row[label] = row[label]["tap_age"]
        reports.append(report)
    print(json.dumps(reports, indent=2))
    if not options.allow_failures and any(r["failed"] or r["count"] != r["expected"] for r in reports):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
