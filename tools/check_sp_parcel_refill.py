#!/usr/bin/env python3
"""Decode CPU refill and SP parcel observations from PCR1 through PCR4."""

import argparse
from fractions import Fraction
from hashlib import sha256
from itertools import combinations, groupby
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">27I")
ROW = Struct(">63I")
SCOPED_ID, PARAMETER, SHIFT_PARAMETER, LENGTH_PARAMETER = 1510, 44, 45, 47
PCR1, PCR2, PCR3, PCR4 = 0x50435231, 0x50435232, 0x50435233, 0x50435234
OPENING_ID = 2412
OPENING_PHASES = (4, 6, 8)
OPENING_SLOTS = tuple(range(148, 173, 4))
OPENING_ARMS = (0, 3, 1)
OPENING_LINES = (*range(134, 173, 2), *range(182, 193, 2))
LENGTH_EXTRA = Struct(">21I")
OPENING_EXTRA = Struct(">101I")
LENGTH_ARMS = ((0, 128), (0, 256), (0, 320), (3, 320), (1, 320))
LENGTH_OFFSETS = tuple(range(-16, 49, 4))
CLOSED_PHASES = tuple(range(0, len(LENGTH_OFFSETS), 4))
ARMS = ("live_warm", "live_miss", "dry_warm", "dry_miss", "parked_miss", "cursor", "busy")
SLOTS = (
    (0, 12, 24, 36, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120,
     128, 136, 144, 152, 160, 168, 176, 184, 192, 208, 224, 256, 288),
    (24, 56, 72, 88, 104, 120, 136, 160, 192, 256),
)
SHIFT_GROUPS = ("closed", "normal", "right16", "later32", "normal_repeat")
SHIFT_LOADS = (104, 120, 136, 144, 160, 176, 192)
SHIFT_TAPS = (56, 64, 72, 80, 88)
SHIFT_H_START = (0, 0x006C02EC, 0x007C02FC, 0x006C02EC, 0x006C02EC)
ARM_NAMES = ARMS + ("offer",)
HEADER_FIELDS = (
    "magic version expected count stride flags closed_slots visible_slots arms code release demand live "
    "target alias source length local primer sp_start sp_offer sp_break scan scan_hash dpc line release_age"
).split()
ROW_FIELDS = "sequence visit video phase slots arm flags ri_before ri_after".split()
CLOCK_FIELDS = (
    "address seed entry release_word expect_irq previous beam edge_lo edge_hi release_lo release_hi "
    "load_lo load_hi value negative_lo negative_hi positive_lo positive_hi cause "
    "tag_before tag_after saved_lo saved_hi reserved"
).split()
SP_FIELDS = "status pc mem dram rd wr".split()


def elapsed(after, before):
    return (after - before + (1 << 31)) % (1 << 32) - (1 << 31)


def intersect(windows):
    windows = iter(windows)
    a, b = next(windows)
    for lo, hi in windows:
        a, b = max(a, lo), min(b, hi)
    return [a, b] if a <= b else None


def schedule_rows(shift):
    if shift:
        cells = [(phase, slots, arm) for phase, slots in enumerate(SHIFT_LOADS) for arm in range(4)]
        cells += [(phase, slots, arm) for phase, slots in enumerate(SHIFT_TAPS, len(SHIFT_LOADS))
                  for arm in (7, 6)]
        displays = range(len(SHIFT_GROUPS))
        return [(visit, display, *cell) for visit in range(2)
                for display in (reversed(displays) if visit else displays)
                for cell in (reversed(cells) if visit else cells)]
    schedule = []
    for display, ages in enumerate(SLOTS):
        cells = [(phase, slots, arm) for phase, slots in enumerate(ages) for arm in range(len(ARMS))]
        for visit, ordered in ((0, cells), (1, reversed(cells))):
            schedule.extend((visit, display, *cell) for cell in ordered)
    return schedule


def length_schedule():
    for visit, display_order in ((0, (1, 0)), (1, (0, 1))):
        for display in display_order:
            phases = tuple(range(len(LENGTH_OFFSETS))) if display else CLOSED_PHASES
            cells = [(phase, arm, length) for phase in phases for arm, length in LENGTH_ARMS]
            for phase, arm, length in reversed(cells) if visit else cells:
                yield visit, display, phase, 160, arm, length


def opening_schedule():
    for visit in range(4):
        reverse = visit % 2
        for display in ((0, 1) if reverse else (1, 0)):
            slots = OPENING_SLOTS if display else (160,)
            cells = [(phase, slot, arm) for phase in OPENING_PHASES for slot in slots for arm in OPENING_ARMS]
            for phase, slot, arm in reversed(cells) if reverse else cells:
                yield visit, display, phase, slot, arm, 320


def decode_edges(extra, c):
    edges = [dict(zip(("previous", "beam", "lo", "hi"), extra[i:i+4], strict=True))
             for i in range(1, len(extra), 4)]
    edges.append(dict(previous=c["previous"], beam=c["beam"], lo=c["edge_lo"], hi=c["edge_hi"]))
    for a, b in zip(edges, edges[1:]):
        b["period"] = [elapsed(b["lo"], a["hi"]), elapsed(b["hi"], a["lo"])]
        b["sample_to_sample"] = elapsed(b["hi"], a["hi"])
    return edges


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated PCR header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    shift = p["magic"] == PCR2
    length = p["magic"] == PCR3
    opening = p["magic"] == PCR4
    modes = {PCR1: (SCOPED_ID, PARAMETER, "PCR1"), PCR2: (SCOPED_ID, SHIFT_PARAMETER, "PCR2"),
             PCR3: (SCOPED_ID, LENGTH_PARAMETER, "PCR3"), PCR4: (OPENING_ID, 0, "PCR4")}
    if p["magic"] not in modes:
        raise ValueError("Invalid PCR signature")
    test_id, parameter, magic = modes[p["magic"]]
    if mailbox:
        key = (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"])
        if key != (test_id, parameter, 0, magic):
            raise ValueError(f"Expected the #{test_id} {magic} mailbox")
    stride = ROW.size
    if length:
        counts = (len(CLOSED_PHASES), len(LENGTH_OFFSETS), len(LENGTH_ARMS))
        stride += LENGTH_EXTRA.size
        schedule = list(length_schedule())
    elif opening:
        counts = (len(OPENING_PHASES), len(OPENING_PHASES) * len(OPENING_SLOTS), len(OPENING_ARMS))
        stride += OPENING_EXTRA.size
        schedule = list(opening_schedule())
    else:
        counts = (len(SHIFT_LOADS), len(SHIFT_TAPS), 4) if shift else (len(SLOTS[0]), len(SLOTS[1]), len(ARMS))
        schedule = schedule_rows(shift)
    if (p["version"], p["stride"], p["closed_slots"], p["visible_slots"], p["arms"]) != (1, stride, *counts):
        raise ValueError("Invalid PCR layout")
    if p["expected"] != len(schedule) or p["count"] > p["expected"] or len(data) != HEADER.size + p["count"] * stride:
        raise ValueError("Invalid PCR packet length")
    rows = []
    for i, offset in enumerate(range(HEADER.size, len(data), stride)):
        vals = ROW.unpack_from(data, offset)
        r = dict(zip(ROW_FIELDS, vals[:9], strict=True))
        if r["sequence"] != i + 1 or tuple(r[k] for k in ROW_FIELDS[1:6]) != schedule[i][:5]:
            raise ValueError(f"Invalid PCR visit order at row {i + 1}")
        r["arm_name"] = ARM_NAMES[r["arm"]]
        r["vi"] = list(vals[9:16])
        r["sp_before"] = dict(zip(SP_FIELDS, vals[16:22], strict=True))
        r["sp_after"] = dict(zip(SP_FIELDS, vals[22:28], strict=True))
        r["dpc"] = list(vals[28:32])
        r.update(zip(("pending", "ack", "mi_lo", "mi_hi", "busy_polls", "dma_hash", "guard_errors"),
                     vals[32:39], strict=True))
        c = dict(zip(CLOCK_FIELDS, vals[39:], strict=True))
        r["clock"] = c
        r["release"] = [elapsed(c["release_lo"], c["edge_hi"]), elapsed(c["release_hi"], c["edge_lo"])]
        r["opening"] = [elapsed(c["load_lo"], c["release_hi"]), elapsed(c["load_lo"], c["release_lo"])]
        r["sample"] = [elapsed(c["load_lo"], c["release_hi"]), elapsed(c["load_hi"], c["release_lo"])]
        r["load_count"] = elapsed(c["load_hi"], c["load_lo"])
        r["irq"] = None
        if c["cause"] & 0x400:
            r["irq"] = [elapsed(c["negative_lo"], c["release_hi"]) if c["negative_hi"] else None,
                        elapsed(c["positive_hi"], c["release_lo"])]
        if r["arm_name"] == "cursor":
            r["progress"] = c["value"] - p["source"] if c["value"] != r["sp_before"]["dram"] else None
        if shift:
            r["group_name"] = SHIFT_GROUPS[r["video"]]
            r["line_opening"] = [elapsed(c["load_lo"], c["edge_hi"]), elapsed(c["load_lo"], c["edge_lo"])]
            if r["arm_name"] == "offer":
                r["marker_seen"] = bool(c["value"] & 0x80)
        if length or opening:
            layout = OPENING_EXTRA if opening else LENGTH_EXTRA
            extra = layout.unpack_from(data, offset + ROW.size)
            if extra[0] != schedule[i][5]:
                raise ValueError(f"Invalid {magic} descriptor at row {i + 1}")
            r["descriptor_bytes"] = extra[0]
            r["dma_bytes"] = 0 if r["arm_name"] == "dry_miss" else extra[0]
            r["gate_offset"] = LENGTH_OFFSETS[r["phase"]]
            r["group_name"] = "normal" if r["video"] else "closed"
            if opening:
                # The shared runner writes lines 182–190 ahead of the added earlier witnesses.
                extra = (extra[0], *extra[LENGTH_EXTRA.size // 4:], *extra[1:LENGTH_EXTRA.size // 4])
                r["nominal_opening"] = 83 + (r["slots"] - 160) // 2
            r["edges"] = decode_edges(extra, c)
            r["line_opening"] = [elapsed(c["load_lo"], c["edge_hi"]), elapsed(c["load_lo"], c["edge_lo"])]
        rows.append(r)
    return p | {"rows": rows, "sha256": sha256(data).hexdigest()}


def check(p):
    if p["flags"] or p["count"] != p["expected"]:
        bad = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PCR {p['count']}/{p['expected']} flags {p['flags']:#x}, rows {bad[:16]}")
    if p["source"] & 0x7ff or p["length"] != 320 or p["target"] & 15 or (p["target"] ^ p["alias"]) & 0x1fff:
        raise ValueError("Invalid PCR source geometry or cache alias")
    for r in p["rows"]:
        c = r["clock"]
        parked = r["arm_name"] == "parked_miss"
        live = r["arm_name"] in ("live_warm", "live_miss", "cursor", "busy", "offer")
        if (r["flags"] or r["guard_errors"] or (r["pending"] & 0x21) != (not parked) or r["ack"] & 0x21
                or bool(r["irq"]) != (not parked) or r["sp_after"]["pc"] != (
                    p["sp_start"] if parked else p["sp_break"] + 4)):
            raise ValueError(f"Invalid PCR terminal witness at row {r['sequence']}")
        length = r.get("descriptor_bytes", p["length"])
        if live and (r["sp_after"]["dram"] != p["source"] + length or
                     r["sp_after"]["mem"] != p["local"] + length):
            raise ValueError(f"Invalid PCR terminal DMA at row {r['sequence']}")
        if c["entry"] != p["demand"] - 4 - 4 * r["slots"] or not 0 < r["load_count"] < 256:
            raise ValueError(f"Invalid PCR fixed LW aperture at row {r['sequence']}")
        if p["magic"] == PCR2:
            group = r["video"]
            age = p["release_age"] + (32 if r["group_name"] == "later32" else 0)
            marker = p["sp_offer"] - 16 if r["arm_name"] == "offer" else 0
            if r["vi"][2] != SHIFT_H_START[group] or r["release"][0] < age or c["reserved"] != marker:
                raise ValueError(f"Invalid PCR2 layout or launch at row {r['sequence']}")
        if p["magic"] in (PCR3, PCR4):
            age = p["release_age"] + r["gate_offset"]
            if (r["vi"][2] != SHIFT_H_START[r["video"]] or not age <= r["release"][0] < age + 32
                    or r["opening"][0] < r["slots"] // 2 or c["reserved"] != 0):
                raise ValueError(f"Invalid PCR launch at row {r['sequence']}")
            lines = OPENING_LINES if p["magic"] == PCR4 else range(182, 193, 2)
            for beam, edge in zip(lines, r["edges"], strict=True):
                if ((edge["previous"] & 0x3fe, edge["beam"] & 0x3fe) != (beam - 2, beam)
                        or not 0 < elapsed(edge["hi"], edge["lo"]) < 128
                        or ("period" in edge and edge["period"][0] <= 0)):
                    raise ValueError(f"Invalid PCR adjacent VI edge at row {r['sequence']}")


def compare_length(p):
    groups = {}
    for r in p["rows"]:
        if not r["flags"]:
            group = groups.setdefault((r["visit"], r["video"], r["gate_offset"]), {})
            name = f"warm_{r['dma_bytes']}" if r["arm_name"] == "live_warm" else r["arm_name"]
            group[name] = r
    for (visit, video, offset), group in groups.items():
        for lhs, rhs in (("warm_256", "warm_128"), ("warm_320", "warm_256"),
                         ("live_miss", "dry_miss"), ("live_miss", "warm_320")):
            a, b = group.get(lhs), group.get(rhs)
            if not a or not b:
                continue
            release = intersect([a["release"], b["release"]])
            opening = intersect([a["opening"], b["opening"]])
            irq = (subtract(a["irq"], b["irq"])
                   if all(r["irq"] and r["irq"][0] is not None for r in (a, b)) else None)
            yield dict(visit=visit, video=video, gate_offset=offset, operands=[lhs, rhs],
                       release=release, opening=opening, cpu_delta=a["load_count"] - b["load_count"],
                       busy_poll_delta=a["busy_polls"] - b["busy_polls"], irq_delta=irq,
                       same_ri=all(a[k] == b[k] for k in ("ri_before", "ri_after")),
                       rows=[a["sequence"], b["sequence"]])


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def project_edges(samples, anchor):
    """Bound a common cadence between samples (ordinal, Count lo, Count hi)."""
    windows = [(i, elapsed(lo, anchor), elapsed(hi, anchor)) for i, lo, hi in samples]
    allowed = intersect(
        [Fraction(b_lo - a_hi, b - a), Fraction(b_hi - a_lo, b - a)]
        for (a, a_lo, a_hi), (b, b_lo, b_hi) in combinations(windows, 2))
    if allowed is None:
        return None
    edges = {}
    for target, _, _ in windows:
        edges[target] = intersect(
            [lo + min((target - i) * p for p in allowed),
             hi + max((target - i) * p for p in allowed)]
            for i, lo, hi in windows)
    return allowed, edges


def fit_aperture(row, anchor, edge, period):
    c = row["clock"]
    release = [elapsed(c[k], anchor) for k in ("release_lo", "release_hi")]
    opening = elapsed(c["load_lo"], anchor)
    return dict(edge=list(map(float, edge)), period=list(map(float, period)),
                release=list(map(float, subtract(release, edge))),
                opening=list(map(float, subtract([opening, opening], edge))))


def opening_phase(rows):
    """Keep single-field line fits and consecutive-field fits independent."""
    for row in rows:
        if row["flags"]:
            continue
        samples = [((e["beam"] & 0x3fe) // 2, e["lo"], e["hi"]) for e in row["edges"]]
        anchor = samples[0][1]
        fit = project_edges(samples, anchor)
        if fit:
            period, edges = fit
            row["line_fit"] = fit_aperture(row, anchor, edges[samples[-1][0]], period)

    for _, group in groupby(rows, key=lambda r: r["video"]):
        segment = list(group)
        samples = [(i, r["clock"]["edge_lo"], r["clock"]["edge_hi"]) for i, r in enumerate(segment)]
        # Check that no whole fields or geometry changes intervene.
        if len(samples) < 2 or any(r["flags"] for r in segment):
            continue
        if any(not 780000 < elapsed(b[2], a[2]) < 787000 for a, b in zip(samples, samples[1:])):
            continue
        local_samples = []
        for (i, lo, hi), row in zip(samples, segment, strict=True):
            if "line_fit" in row:
                a, b = row["line_fit"]["edge"]
                early = row["edges"][0]["lo"]
                lo, hi = (early + floor(a)) & 0xffffffff, (early + ceil(b)) & 0xffffffff
            local_samples.append((i, lo, hi))
        anchor = samples[0][1]
        for name, inputs in (("field_fit", samples), ("joint_fit", local_samples)):
            fit = project_edges(inputs, anchor)
            if fit:
                period, edges = fit
                for i, row in enumerate(segment):
                    row[name] = fit_aperture(row, anchor, edges[i], period)
                    row["field_series"] = segment[0]["sequence"]
                    row["field_index"] = i


def relative_field_phase(a, b):
    """Compare release and LW stamps with the common field origin canceled."""
    if not a.get("field_series") or a["field_series"] != b.get("field_series"):
        return None
    fit = a["joint_fit"] if "joint_fit" in a else a["field_fit"]
    n = a["field_index"] - b["field_index"]
    shift = sorted(n * p for p in fit["period"])
    x, y = a["clock"], b["clock"]
    release = [elapsed(x["release_lo"], y["release_hi"]), elapsed(x["release_hi"], y["release_lo"])]
    opening = elapsed(x["load_lo"], y["load_lo"])
    # The two Count stamps can have different fractions of a Count tick.
    # Expand the signed intervals by one Count at each end.
    return dict(fields=n, release=subtract([release[0] - 1, release[1] + 1], shift),
                opening=subtract([opening - 1, opening + 1], shift))


def compare_opening(p):
    opening_phase(p["rows"])
    groups = {}
    for r in p["rows"]:
        if not r["flags"]:
            key = (r["video"], r["gate_offset"], r["nominal_opening"])
            groups.setdefault(key, {})[r["visit"], r["arm_name"]] = r
    for (video, offset, opening), group in groups.items():
        for (visit, arm), live in group.items():
            if arm != "live_miss":
                continue
            previous_group = groups.get((video, offset, opening - 2), {})
            if previous := previous_group.get((visit, arm)):
                live["previous_cut"] = dict(row=previous["sequence"], load_delta=live["load_count"] - previous["load_count"],
                                            busy_delta=live["busy_polls"] - previous["busy_polls"],
                                            field_phase=relative_field_phase(live, previous))
            for mate in (visit, visit ^ 1):
                controls = [group.get((mate, a)) for a in ("dry_miss", "live_warm")]
                if None in controls:
                    continue
                dry, warm = controls
                rows = (live, dry, warm)
                fits = {}
                for method in ("line_fit", "field_fit", "joint_fit"):
                    if all(method in r for r in rows):
                        fits[method] = {k: intersect(r[method][k] for r in rows)
                                        for k in ("release", "opening")}
                pairs = {"live_minus_dry": dry, "live_minus_warm": warm}
                yield dict(video=video, gate_offset=offset, nominal_opening=opening,
                           visit=visit, control_visit=mate,
                           release=intersect(r["release"] for r in rows),
                           opening=intersect(r["opening"] for r in rows),
                           same_ri=all(live[k] == dry[k] == warm[k] for k in ("ri_before", "ri_after")),
                           pair_ri={k: [live["ri_before"] == r["ri_before"], live["ri_after"] == r["ri_after"]]
                                    for k, r in pairs.items()},
                           fits=fits, relative_phase={k: relative_field_phase(live, r) for k, r in pairs.items()},
                           rows=[r["sequence"] for r in rows],
                           load_counts=[r["load_count"] for r in rows],
                           busy_polls=[r["busy_polls"] for r in rows],
                           live_minus_dry=live["load_count"] - dry["load_count"],
                           live_minus_warm=live["load_count"] - warm["load_count"],
                           busy_live_minus_warm=live["busy_polls"] - warm["busy_polls"],
                           break_live_minus_warm=subtract(live["irq"], warm["irq"])
                           if all(r["irq"] and r["irq"][0] is not None for r in (live, warm)) else None)


def compare(p):
    if p["magic"] == PCR3:
        yield from compare_length(p)
        return
    if p["magic"] == PCR4:
        yield from compare_opening(p)
        return
    keys = ("visit", "video", "phase")
    indexed = {}
    for r in p["rows"]:
        if not r["flags"]:
            indexed.setdefault(tuple(r[k] for k in keys), {})[r["arm_name"]] = r
    for key, group in indexed.items():
        for name, akey, bkey in (
            ("live_vs_dry_miss", "live_miss", "dry_miss"),
            ("live_vs_parked_miss", "live_miss", "parked_miss"),
            ("live_vs_dry_warm", "live_warm", "dry_warm"),
            ("live_miss_vs_warm", "live_miss", "live_warm"),
            ("dry_miss_vs_warm", "dry_miss", "dry_warm"),
        ):
            a, b = group.get(akey), group.get(bkey)
            if not a or not b:
                continue
            aperture = intersect([a["opening"], b["opening"]])
            release = intersect([a["release"], b["release"]])
            if not aperture or not release:
                continue
            irq = None
            if a["irq"] and b["irq"] and a["irq"][0] is not None and b["irq"][0] is not None:
                irq = subtract(a["irq"], b["irq"])
            yield dict(zip(keys, key, strict=True)) | dict(
                name=name, slots=a["slots"], release=release, opening=aperture,
                cpu_delta=a["load_count"] - b["load_count"], irq_delta=irq,
                same_ri_before=a["ri_before"] == b["ri_before"],
                same_ri_after=a["ri_after"] == b["ri_after"],
                rows=[a["sequence"], b["sequence"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        print(json.dumps(p | {"comparisons": list(compare(p))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
