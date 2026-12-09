#!/usr/bin/env python3
"""Verify #1507 and compare its separately observed SP and DPC apertures."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">7I2i43I")
END_PHASES = (-208, -96, 64, 192)
FETCH_CUTS = (128, 256, 512)
MILESTONE_CUTS = (-48, 0, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 64, 72, 96, 144, 288, 512)
MILESTONE_OBSERVERS = ("current", "dram", "rd_len", "status", "tag128", "tag256", "tag320")
OBSERVERS = MILESTONE_OBSERVERS + ("rounds",)
TRAFFIC = ("parked", "single", "repeated")
GATES = {"blank": 0, "visible": 0x006c02ec}
FETCH = [
    ("fetch", mode, tap, phase, phase + age)
    for mode, phase, age, tap in product(TRAFFIC, END_PHASES, FETCH_CUTS, OBSERVERS[:3])
]
MILESTONE = [("milestone", "single", tap, -96, age) for age, tap in product(MILESTONE_CUTS, MILESTONE_OBSERVERS)]
ARMS = FETCH + MILESTONE
REPEAT_PROGRESS = [
    ("repeat_progress", "repeated", observer, 192, age)
    for age, observers in ((192, OBSERVERS), (704, OBSERVERS[3:]))
    for observer in observers
]
REPEAT_INTERMEDIATE = [
    ("repeat_intermediate", "repeated", observer, 192, 192 + age)
    for age, observer in product((128, 256), ("status", "rounds"))
] + [("repeat_intermediate", "parked", "current", 192, 576)] + [
    ("repeat_intermediate", "repeated", observer, 192, 576)
    for observer in (*OBSERVERS[:4], "rounds")
]
VISIT_KINDS = ("fetch", "milestone", "repeat_progress", "repeat_intermediate")


def diff(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(a, b):
    return [diff(a[0], b[1]), diff(a[1], b[0])]


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def word(offset):
    return 0x716d9bc3 ^ ((offset // 4 - 1) * 0x10001)


def decode(raw):
    if len(raw) < HEADER.size or raw[:4] != b"MSP2":
        raise ValueError(f"Invalid mapped SP packet size or magic ({len(raw)} bytes)")
    (_, version, ready, failed, complete, count, source, start, prefix, end,
     origin, control, vertical, line, launch, followup) = HEADER.unpack_from(raw)
    if version not in (2, 3, 4):
        raise ValueError(f"Unsupported mapped SP packet version {version}")
    visits = ARMS.copy()
    if version >= 3:
        visits.extend(REPEAT_PROGRESS)
    if version >= 4:
        visits.extend(REPEAT_INTERMEDIATE)
    expected_rows = 4 * len(visits)
    if len(raw) != HEADER.size + expected_rows * ROW.size:
        raise ValueError(f"Invalid mapped SP packet size ({len(raw)} bytes)")
    words = list(ROW.iter_unpack(raw[HEADER.size:]))
    timing_bits = 2 | 4 | 0x200 | 0x400
    if version >= 4:
        timing_bits |= 0x800 | 0x1000
    timing_score = failed & timing_bits
    if (ready, failed & ~timing_score, complete, count) != (1, 0, expected_rows, expected_rows):
        failures = [(r[0], hex(r[1])) for r in words if r[1]]
        raise ValueError(f"Guest failure {failed:#x}, {complete}/{count} complete: {failures[:12]}")
    if ((source, start, origin, control, vertical, line, launch, followup)
            != (0x279400, 0x270000, 0x1aed80, 0x13016, 0x002501ff, 192, 2048, 1024)
            or prefix != start + 1544 or end != prefix + 8):
        raise ValueError("Unexpected workload addresses, VI geometry or deadlines")
    schedule = []
    for visit, gates, arms in ((0, GATES, visits), (1, reversed(GATES), reversed(visits))):
        arms = tuple(arms)
        schedule.extend((visit, gate, *arm) for gate, arm in product(gates, arms))

    rows = []
    for sequence, (w, key) in enumerate(zip(words, schedule, strict=True), 1):
        visit, gate, kind, mode, observer, skew, tap_phase = key
        if w[:9] != (sequence, 0, visit, VISIT_KINDS.index(kind), GATES[gate],
                     TRAFFIC.index(mode), OBSERVERS.index(observer), skew, tap_phase):
            raise ValueError(f"Visit {sequence}: unexpected arm metadata {w[:9]}")
        samples = {}
        for i, label in enumerate(("previous_beam", "edge", "release", "first_end", "tap",
                                   "after_beam", "full_sync", "dp")):
            lo, hi, value = w[9 + i * 3:12 + i * 3]
            if not 0 <= diff(hi, lo) < 100_000:
                raise ValueError(f"Visit {sequence}: malformed {label} bracket")
            samples[label] = {"count": [lo, hi], "value": value}
        pre, terminal = w[33:37], w[37:42]
        before, pre_ack_sp, ack_sp, opening_current, final_current, final_status, ack_dp = w[42:49]
        if (pre[1:3] != (source + 0x208, 0xff8) or pre[3] & 15 != 1 or before & 0x20
                or not samples["dp"]["value"] & 0x20 or ack_dp & 0x20
                or not start <= opening_current <= prefix or opening_current % 8
                or final_current != end or final_status & 0x742 or any(w[49:])):
            raise ValueError(f"Visit {sequence}: terminal register or guard mismatch")
        ran = mode != "parked"
        expected_sp = (0x540, source + 320, 0xff8, 3, 0) if ran else (*pre[:3], 1, 1)
        if (terminal[:3] + (terminal[3] & 15, terminal[4]) != expected_sp
                or bool(pre_ack_sp & 1) != ran or ack_sp & 1
                or samples["release"]["value"] != (1 if ran else 2)
                or samples["first_end"]["value"] != prefix or samples["full_sync"]["value"] != end):
            raise ValueError(f"Visit {sequence}: write, DMA or raw SP edge mismatch")
        previous, edge, after = (samples[x] for x in ("previous_beam", "edge", "after_beam"))
        if tuple(x["value"] & 0x3fe for x in (previous, edge, after)) != (190, 192, 192):
            raise ValueError(f"Visit {sequence}: wrong beam aperture")
        opening = [previous["count"][0], edge["count"][1]]
        release, offer, tap, append, irq = (samples[x]["count"] for x in
                                           ("release", "first_end", "tap", "full_sync", "dp"))
        epoch = edge["count"][1] + launch
        if (any(diff(stamp[0], epoch + age) < 0 for stamp, age in ((release, 0), (offer, skew), (tap, tap_phase)))
                or diff(append[0], epoch + followup) < 0):
            raise ValueError(f"Visit {sequence}: event before deadline")
        value = samples["tap"]["value"]
        row = dict(sequence=sequence, visit=visit, scanout=gate, kind=kind, traffic=mode, observer=observer,
                   planned_end_minus_release=skew, planned_tap_minus_release=tap_phase,
                   planned_tap_minus_end=tap_phase - skew, beam_edge=opening, samples=samples,
                   release_after_edge=relative(release, opening), end_after_edge=relative(offer, opening),
                   end_after_release=relative(offer, release), tap_after_edge=relative(tap, opening),
                   tap_after_end=relative(tap, offer), tap_after_release=relative(tap, release),
                   dp_after_full_sync=relative(irq, append), baseline_sp=pre, terminal_sp=terminal,
                   mi_before_full_sync=before, mi_pre_sp_ack=pre_ack_sp, mi_after_sp_ack=ack_sp,
                   dpc_before_full_sync=opening_current, terminal_current=final_current,
                   terminal_status=final_status, mi_after_dp_ack=ack_dp, errors=w[49:])
        if observer == "current":
            if not start <= value <= prefix or value % 8:
                raise ValueError(f"Visit {sequence}: invalid prefix cursor {value:#x}")
            row["fetched_bytes"] = value - start
        elif observer == "dram":
            row["cursor_progress"] = value - source if source <= value <= source + 320 else None
        elif observer == "status":
            row["sp_dma_busy"] = bool(value & 4)
        elif observer == "rounds":
            if value > 64:
                raise ValueError(f"Visit {sequence}: invalid remaining-round count")
            row["completed_rounds"] = 64 - value
        elif observer.startswith("tag"):
            expected = word(int(observer[3:]))
            if value not in (expected, expected ^ 0xffffffff):
                raise ValueError(f"Visit {sequence}: corrupt intermediate DMEM tag")
            row["tag_received"] = value == expected
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), version=version, source=source, start=start,
                prefix_end=prefix, final_end=end, vi_origin=origin, timing_score=timing_score, rows=rows)


def matched_apertures(a, b):
    return all(overlap(a[key], b[key]) for key in
               ("end_after_edge", "end_after_release", "tap_after_edge", "tap_after_end"))


def contrasts(rows):
    index = {(r["visit"], r["scanout"], r["planned_end_minus_release"], r["planned_tap_minus_end"], r["traffic"]): r
             for r in rows if r["kind"] in ("fetch", "repeat_intermediate") and r["observer"] == "current"}
    for key, parked in index.items():
        if key[-1] != "parked":
            continue
        for mode in ("single", "repeated"):
            active = index.get(key[:-1] + (mode,))
            if active is None:
                continue
            matched = matched_apertures(active, parked)
            yield dict(visit=key[0], scanout=key[1], planned_end_minus_release=key[2],
                       planned_tap_minus_end=key[3], traffic=mode, matched=matched,
                       sequences=[active["sequence"], parked["sequence"]],
                       active_bytes=active["fetched_bytes"], parked_bytes=parked["fetched_bytes"],
                       active_minus_parked=active["fetched_bytes"] - parked["fetched_bytes"])


def milestones(rows):
    # The matched opposite observers only establish order when their
    # release-relative apertures do not intersect.
    groups = {}
    for row in rows:
        if row["kind"] != "milestone":
            continue
        key = row["visit"], row["scanout"]
        groups.setdefault(key, {}).setdefault(row["observer"], []).append(row)
    for (visit, scanout), observers in groups.items():
        current = sorted(observers["current"], key=lambda row: row["tap_after_release"])
        for name, samples in observers.items():
            if name == "current":
                continue
            for row in samples:
                aperture = row["tap_after_release"]
                before = [x for x in current if x["tap_after_release"][1] < aperture[0]]
                during = [x for x in current if overlap(x["tap_after_release"], aperture)]
                after = [x for x in current if x["tap_after_release"][0] > aperture[1]]
                yield dict(visit=visit, scanout=scanout, observer=name, sequence=row["sequence"],
                           tap_after_release=aperture, value=row["samples"]["tap"]["value"],
                           previous_current=before[-1]["sequence"] if before else None,
                           intersecting_current=[x["sequence"] for x in during],
                           next_current=after[0]["sequence"] if after else None)


def repeated_progress(rows):
    groups = {}
    for row in rows:
        age = row["planned_tap_minus_end"]
        if row["traffic"] == "repeated" and row["planned_end_minus_release"] == 192:
            key = row["visit"], row["scanout"], age
            groups.setdefault(key, {})[row["observer"]] = row
    for (visit, gate, age), observers in groups.items():
        if "rounds" not in observers:
            continue
        current = observers["current"]
        yield dict(visit=visit, scanout=gate, planned_tap_minus_end=age,
                   fetched_bytes=current["fetched_bytes"],
                   observations={
                       name: dict(sequence=row["sequence"], raw=row["samples"]["tap"]["value"],
                                  tap_after_end=row["tap_after_end"],
                                  tap_after_release=row["tap_after_release"],
                                  intersects_current=matched_apertures(row, current)
                                  and overlap(row["tap_after_release"], current["tap_after_release"]))
                       for name, row in observers.items()
                   })


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check-timing", action="store_true", help="Require the hardware timing score")
    args = parser.parse_args()
    output = []
    for path in args.packets:
        report = decode(path.read_bytes())
        if args.check_timing and report["timing_score"]:
            raise ValueError(f"{path}: guest timing mask {report['timing_score']:#x}")
        report["file"] = str(path)
        report["signed_current"] = list(contrasts(report["rows"]))
        report["milestones"] = list(milestones(report["rows"]))
        if report["version"] >= 3:
            report["repeated_progress"] = list(repeated_progress(report["rows"]))
        output.append(report)
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
