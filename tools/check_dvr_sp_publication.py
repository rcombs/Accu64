#!/usr/bin/env python3
"""Decode #2680 DVR1 CPU-started SP cursor, return and payload cuts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">32I")
ROW = Struct(">28I")
GAPS = (*range(1, 17), 20, 24, 32, 40, 64, 96, 160)
LONG_GAPS = (*range(1, 17), 20, 21, 22, 23, 24, 64, 96)
DRY = (1, 16, 64)
OTHER = (1, 2, 16)
RELEASE_GAPS = ((1, *range(43, 57), 160), (1, *range(70, 81), 160),
                (1, *range(43, 52), 160), (1, *range(70, 81), 160),
                (1, *range(49, 57), 160))
REGISTER_GAPS = (1, *range(5, 15), *range(20, 28), 160)
REGISTER_PAGE_GAPS = (22, 23, 160)
SECOND_GAPS = (1, *range(19, 47), 160)
SECOND_CONTROLS = (1, 19, 22, 23, 26, 27, 32, 40, 46, 160)
SECOND_PAGES = (*range(21, 33), 160)
THIRD_GAPS = (1, *range(21, 34), *range(46, 76), 160)
LAUNCH_GAPS = (*range(1, 18), 160)
REPLY_GAPS = (1, 6, *range(8, 16), *range(22, 33), 160)
WIDTH_GAPS = (1, 6, *range(8, 16), 160)
LOCAL_LENGTHS = (8, 120, 128, 136)
LOCAL_ACTIVE_GAPS = tuple((1, *span, 160) for span in
                          (range(21, 28), range(40, 49), range(42, 50), range(49, 57)))
SHAPES = ("dry-128", "dry-256", "dma-128", "dma-256", "other-page-128", "split-256", "next-page-256", "dma-384")
TAPS = ("dram", "mem", "busy", "rd-len", "first", "last", "issue-cut")
ALL_TAPS = (*TAPS, "status", "imem", "vi-width", "mi-version", "dpc-status")
RELEASE_TAPS = (2, 7, 4, 5, 8, 6)
REGISTER_TAPS = (0, 7, 9, 10, 6)
CONTINUATION_TAPS = (0, 9, 10, 6)
LAUNCH_TAPS = (0, 9, 10, 6)
REPLY_TAPS = (0, 9, 11, 6)
LAUNCH_ARMS = ("nop", "write-addr", "dma-128")
REPLY_ARMS = (*LAUNCH_ARMS, "dma-256")
WIDTH_ARMS = (*LAUNCH_ARMS, "dma-8", "dma-120", "dma-136")
LOCAL_TAPS = (2, 5, 8, 6)
LOCAL_ARMS = tuple(f"{arm}-{length}" for arm, length in
                   product(("dry", "write-addr", "dma"), LOCAL_LENGTHS))
BEAT_TAPS = (2, 8, 6)
BEAT_SHORT = (
    ("dry", 128, 0, 20, 35), ("dry", 128, 8, 22, 35),
    ("write-addr", 128, 0, 0, 0), ("write-addr", 128, 8, 0, 0),
    ("dma", 8, 0, 20, 28), ("dma", 16, 0, 20, 31),
    ("dma", 24, 0, 22, 33), ("dma", 24, 8, 22, 33),
    ("dma", 32, 0, 22, 35), ("dma", 32, 8, 22, 35),
)
BEAT_LONG = (
    ("dry", 128, 0, 37, 62), ("dry", 128, 8, 39, 49),
    ("write-addr", 128, 0, 0, 0), ("write-addr", 128, 8, 0, 0),
    ("dma", 112, 0, 37, 48), ("dma", 120, 0, 39, 49),
    ("dma", 120, 8, 39, 49), ("dma", 128, 0, 41, 50),
    ("dma", 136, 0, 48, 58), ("dma", 144, 0, 48, 62),
)
CROSS_GAPS = (*range(1, 20), *range(24, 29), 31, 43, 160)
CROSS_ARMS = (("dry", 128, 0), ("write-addr", 128, 0), ("dma", 32, 0), ("dma", 128, 0))
FIELDS = """shape gap phase tap flags edge_lo edge_hi ri gate0 gate1 gate2 offer0 offer1
            close0 close1 close2 value prime issue read_clocks before_len end_status end_dram
            end_mem end_len end_ri drain_lo drain_hi""".split()


def elapsed(end, start):
    return (end - start) & 0xffffffff


def stamp_offsets(r):
    gate_half = elapsed(r["gate1"], r["gate0"]) - 1
    offer_half = 2 - elapsed(r["offer1"], r["offer0"])
    close_half = elapsed(r["close1"], r["close0"]) - 1
    if (any(half not in (0, 1) for half in (gate_half, offer_half, close_half)) or
            elapsed(r["gate2"], r["gate0"]) != 4 or elapsed(r["close2"], r["close0"]) != 3):
        return None
    offer = 2 * elapsed(r["offer1"], r["gate2"]) + offer_half - gate_half + 1
    close = 2 * elapsed(r["close0"], r["gate2"]) + close_half - gate_half
    return offer, close


def beat_plan(profile):
    return BEAT_LONG if profile >= 0x30 else BEAT_SHORT


def beat_gaps(first, last):
    return (1, *range(first, last + 1), 160) if first else (1, 160)


def beat_name(treatment, length, shift):
    prefix = f"dma-{length}" if treatment == "dma" else treatment
    return f"{prefix}+{shift}"


def grid(version, profile=0):
    if version == 15:
        return (CROSS_GAPS,) * len(CROSS_ARMS), BEAT_TAPS
    if version == 14:
        return tuple(beat_gaps(first, last) for _, _, _, first, last in beat_plan(profile)), BEAT_TAPS
    if version == 8:
        if profile in (0x24, 0x25):
            return (THIRD_GAPS, (), (), (), (), (), (), THIRD_GAPS), CONTINUATION_TAPS
        return (SECOND_GAPS, (), SECOND_CONTROLS, SECOND_GAPS, (), SECOND_PAGES, SECOND_PAGES, ()), CONTINUATION_TAPS
    if version == 10:
        return (LAUNCH_GAPS,) * len(LAUNCH_ARMS), LAUNCH_TAPS
    if version == 11:
        return (REPLY_GAPS,) * len(REPLY_ARMS), REPLY_TAPS
    if version == 12:
        return (WIDTH_GAPS,) * len(WIDTH_ARMS), LAUNCH_TAPS[1:]
    if version == 13:
        return LOCAL_ACTIVE_GAPS + ((1,),) * len(LOCAL_LENGTHS) + LOCAL_ACTIVE_GAPS, LOCAL_TAPS
    if version == 7:
        return (REGISTER_GAPS, (), REGISTER_GAPS, REGISTER_GAPS, (),
                REGISTER_PAGE_GAPS, REGISTER_PAGE_GAPS), REGISTER_TAPS
    if version == 6:
        return RELEASE_GAPS, RELEASE_TAPS
    return (DRY, DRY, GAPS, LONG_GAPS if version == 5 else GAPS, OTHER), tuple(range(len(TAPS)))


def shape_names(version, profile=0):
    if version == 15:
        return tuple(beat_name(*arm) for arm in CROSS_ARMS)
    if version == 14:
        return tuple(beat_name(t, n, shift) for t, n, shift, _, _ in beat_plan(profile))
    return {10: LAUNCH_ARMS, 11: REPLY_ARMS, 12: WIDTH_ARMS, 13: LOCAL_ARMS}.get(version, SHAPES)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated DVR1 SP publication header")
    h = HEADER.unpack_from(data)
    (magic, version, stride, profile, count, expected, flags, ticks, origin, pc, source, local,
     other_source, gate_pc, max_bytes, _) = h[:16]
    profiles = {4: (8, 9), 5: (8, 9), 6: (12, 13), 7: (0x20, 0x21), 8: (0x22, 0x23, 0x24, 0x25),
                10: (0x26, 0x27), 11: (0x28, 0x29), 12: (0x2a, 0x2b), 13: (0x2c, 0x2d),
                14: (0x2e, 0x2f, 0x30, 0x31), 15: (0x32, 0x33)}
    size = 384 if profile in (0x24, 0x25) else 256
    if ((magic, stride, pc, max_bytes) != (0x44565231, ROW.size, 0x801a6380, size)
            or profile not in profiles.get(version, ())):
        raise ValueError("unknown DVR1 SP publication layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2680, profile, 0):
        raise ValueError("DVR1 SP publication selection mismatch")
    cuts, taps = grid(version, profile)
    reverse = profile & 1
    schedule = [(shape, *cell) for shape, gaps in enumerate(cuts)
                for cell in product(gaps, range(6), taps)]
    if reverse:
        schedule.reverse()
    if expected != len(schedule) or count > expected or len(data) != HEADER.size + count * stride:
        raise ValueError("DVR1 SP publication schedule size mismatch")

    rows = []
    shapes = shape_names(version, profile)
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if words[:4] != schedule[i]:
            raise ValueError(f"unexpected DVR1 SP publication visit at row {i}")
        r = dict(zip(FIELDS, words, strict=True))
        if version in (14, 15):
            arms = CROSS_ARMS if version == 15 else beat_plan(profile)
            treatment, length, shift = arms[r["shape"]][:3]
            r.update(source_shift=shift, transfer_bytes=length if treatment == "dma" else 0)
        if version >= 5:
            r["before_dram"], r["before_mem"] = r.pop("drain_lo"), r.pop("drain_hi")
        if version >= 7:
            r["bad_tags"] = r.pop("before_mem")
            if version in (7, 8) and r["tap"] != 6:
                r["excess"] = (r.pop("before_len") ^ 0x80000000) - 0x80000000
        ages = [elapsed(r["gate2"], r[k]) for k in ("edge_hi", "edge_lo")]
        r.update(shape=shapes[r["shape"]], tap=ALL_TAPS[r["tap"]], age=ages,
                 stamp_offsets=stamp_offsets(r))
        r["observed"] = (r["value"] - (r.get("before_dram", source) if r["shape"].startswith("dry") else source)
                         if r["tap"] == "dram" else
                         r["value"] - (r.get("before_mem", local) if r["shape"].startswith("dry") else local)
                         if r["tap"] == "mem" else r["value"])
        if not flags and (r["flags"] or r["stamp_offsets"] is None or r.get("bad_tags")):
            raise ValueError(f"unreported invalid fixture at row {i}")
        if version == 11 and not flags and r["tap"] == "dpc-status" and r["value"] != other_source:
            raise ValueError(f"DVR1 DPC_STATUS changed at row {i}")
        rows.append(r)

    if not flags:
        if version >= 7 and h[23] != h[31]:
            raise ValueError("DVR1 register pending state changed")
        for i in range(0, len(rows), len(taps)):
            group = rows[i:i + len(taps)]
            cut = group[0 if reverse else -1]
            offer, close = cut["stamp_offsets"]
            issue = close - offer - 2
            if elapsed(cut["close0"], cut["value"]) != 1 or any(r["issue"] != issue or
                    r["read_clocks"] != r["stamp_offsets"][1] - r["stamp_offsets"][0] - issue for r in group):
                raise ValueError(f"DVR1 issue/return reconstruction mismatch at row {i}")
        if version in (7, 8):
            fields = ("gap", "phase", "tap")
            dry = {tuple(r[k] for k in fields): r for r in rows if r["shape"] == "dry-128"}
            for r in rows:
                reference = dry[tuple(r[k] for k in fields)]
                if (r["ri"] != reference["ri"]
                        or max(r["age"][0], reference["age"][0]) > min(r["age"][1], reference["age"][1])
                        or r["tap"] != "issue-cut" and r["read_clocks"] - reference["read_clocks"] != r["excess"]):
                    raise ValueError("DVR1 register return does not match its dry control")
    return dict(id=2680, version=version, profile=profile, expected=expected, complete=count, flags=flags,
                elapsed=ticks, origin=origin, read_pc=pc, gate_pc=gate_pc, source=source, local=local,
                **({"idle_dpc_status": other_source} if version == 11 else {"other_source": other_source}),
                bus=h[16:], mailbox=mailbox, rows=rows,
                **({"idle_status": h[15]} if version == 6 else {"vi_width": h[15], "pending": (h[23], h[31])}
                   if version >= 7 else {}))


def launch_contrasts(packet):
    """Calculate signed CPU-clock contrasts only within a matched triplet."""
    rows = {(r["shape"], r["gap"], r["phase"], r["tap"]): r for r in packet["rows"]}
    version = packet["version"]
    cuts, taps = grid(version)
    read_taps = tuple(ALL_TAPS[tap] for tap in taps[:-1])
    transfers = shape_names(version)[2:]
    if version == 12:
        visits = ((gap, phase, tap, arm)
                  for arm, gap, phase, tap in product(transfers, cuts[0], range(6), read_taps))
    else:
        visits = product(cuts[0], range(6), read_taps, transfers)
    contrasts = []
    for gap, phase, tap, dma_arm in visits:
        triplet = [rows.get((shape, gap, phase, tap)) for shape in (*LAUNCH_ARMS[:2], dma_arm)]
        if any(r is None for r in triplet):
            continue
        nop, store, dma = triplet
        age = [max(r["age"][0] for r in triplet), min(r["age"][1] for r in triplet)]
        # Timing and read-value mismatches are measurements on native engines.
        # Setup, phase and tag failures invalidate a contrast.
        matched = (age[0] <= age[1] and len({r["ri"] for r in triplet}) == 1 and
                   all(r["stamp_offsets"] and r["issue"] == gap and not r["bad_tags"] and not r["flags"] & 0x17
                       for r in triplet))
        contrasts.append(dict(gap=gap, phase=phase, tap=tap, bank_age=age, matched=matched,
                              **({"dma": dma_arm} if version == 11 else {}),
                              values=[r["value"] for r in triplet], clocks=[r["read_clocks"] for r in triplet],
                              store_minus_nop=store["read_clocks"] - nop["read_clocks"] if matched else None,
                              dma_minus_store=dma["read_clocks"] - store["read_clocks"] if matched else None))
        if version == 12:
            contrasts[-1]["length"] = int(dma_arm.removeprefix("dma-"))
    return contrasts


def release_edges(packet):
    """Find the first sampled timing change and the first sustained dry timing."""
    rows = {(r["shape"], r["gap"], r["phase"], r["tap"]): r for r in packet["rows"]}
    edges = []
    for shape, dry, cuts in zip(SHAPES[2:5], ("dry-128", "dry-256", "dry-128"), RELEASE_GAPS[2:], strict=True):
        for phase in range(6):
            for tap_id in RELEASE_TAPS[:-1]:
                tap = ALL_TAPS[tap_id]
                pairs = []
                for gap in cuts:
                    active = rows.get((shape, gap, phase, tap))
                    control = rows.get((dry, gap, phase, tap))
                    if active is None or control is None:
                        continue
                    overlap = (not (active["flags"] or control["flags"]) and active["ri"] == control["ri"] and
                               max(active["age"][0], control["age"][0]) <= min(active["age"][1], control["age"][1]))
                    value = active["value"]
                    busy = bool(value & 4) if tap == "status" else bool(value) if tap == "busy" else None
                    pairs.append(dict(gap=gap, matched=overlap, value=value, dry_value=control["value"],
                                      clocks=active["read_clocks"], dry_clocks=control["read_clocks"],
                                      delta=active["read_clocks"] - control["read_clocks"], busy=busy))
                if len(pairs) != len(cuts) or not all(p["matched"] for p in pairs):
                    edges.append(dict(shape=shape, phase=phase, tap=tap, pairs=pairs, matched=False))
                    continue
                first_changed = next((p["gap"] for p in pairs if p["delta"]), None)
                last_changed = max((i for i, p in enumerate(pairs) if p["delta"]), default=-1)
                last_busy = max((i for i, p in enumerate(pairs) if p["busy"]), default=-1)
                settled = pairs[last_changed + 1]["gap"] if last_changed + 1 < len(pairs) else None
                idle = (pairs[last_busy + 1]["gap"] if tap in ("busy", "status") and last_busy + 1 < len(pairs)
                        else None)
                edges.append(dict(shape=shape, phase=phase, tap=tap, pairs=pairs, matched=True,
                                  first_changed=first_changed, first_settled=settled, first_idle=idle))
    return edges


def local_release_edges(packet):
    """Pair same-gap, same-length visits and bracket sustained local release."""
    rows = {(r["shape"], r["gap"], r["phase"], r["tap"]): r for r in packet["rows"]}
    edges = []
    beat = packet["version"] == 14
    active = [(n, shift, beat_name(t, n, shift), beat_name("dry", n, shift),
               beat_name("write-addr", n, shift), beat_gaps(first, last))
              for t, n, shift, first, last in beat_plan(packet["profile"]) if t == "dma"] if beat else [
                  (n, 0, f"dma-{n}", f"dry-{n}", f"write-addr-{n}", gaps)
                  for n, gaps in zip(LOCAL_LENGTHS, LOCAL_ACTIVE_GAPS, strict=True)]
    tap_ids = BEAT_TAPS if beat else LOCAL_TAPS
    for (length, shift, dma_name, dry_name, store_name, gaps), phase, tap in product(
            active, range(6), (ALL_TAPS[t] for t in tap_ids[:-1])):
        dry = rows.get((dry_name, 1, phase, tap))
        store = rows.get((store_name, 1, phase, tap))
        if dry is None or store is None:
            continue
        floor = dry["read_clocks"]
        pairs = []
        for gap in gaps:
            dma = rows.get((dma_name, gap, phase, tap))
            control = rows.get((dry_name, gap, phase, tap))
            if dma is None or control is None:
                continue
            controls = (control, store, dma) if gap == 1 else (control, dma)
            matched = (len({r["ri"] for r in controls}) == 1 and
                       max(r["age"][0] for r in controls) <= min(r["age"][1] for r in controls) and
                       all(r["stamp_offsets"] and r["issue"] == r["gap"] and not (r["flags"] & 0x17)
                           for r in controls))
            pairs.append(dict(gap=gap, clocks=dma["read_clocks"], value=dma["value"],
                              dry_clocks=control["read_clocks"], dry_value=control["value"],
                              dma_minus_nop=dma["read_clocks"] - control["read_clocks"] if matched else None,
                              matched=matched))
        valid = len(pairs) == len(gaps) and all(r["matched"] for r in pairs)
        bracket = None
        if valid:
            key = "value" if tap == "busy" else "dma_minus_nop"
            last_blocked = max((i for i, cell in enumerate(pairs) if cell[key]), default=-1)
            bracket = (pairs[last_blocked]["gap"] if last_blocked >= 0 else None,
                       pairs[last_blocked + 1]["gap"] if last_blocked + 1 < len(pairs) else None)
        early = pairs[0] if pairs and pairs[0]["gap"] == 1 and pairs[0]["matched"] else None
        edges.append(dict(length=length, phase=phase, tap=tap, matched=valid, bracket=bracket,
                          bracketed=bool(bracket and None not in bracket and bracket[1] == bracket[0] + 1),
                          dry_clocks=floor, dry_value=dry["value"], address_store_value=store["value"],
                          address_store_clocks=store["read_clocks"],
                          store_minus_nop=store["read_clocks"] - floor if early else None,
                          dma_minus_store=early["clocks"] - store["read_clocks"] if early else None,
                          pairs=pairs))
        if beat:
            edges[-1]["source_shift"] = shift
    return edges


def continuation_edges(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if row["shape"] != "dry-128" and row["tap"] != "issue-cut" and 19 <= row["gap"] <= 75:
            groups[row["shape"], row["phase"], row["tap"]][row["gap"]] = row
    edges = []
    for (shape, phase, tap), cuts in sorted(groups.items()):
        cursor = []
        latency = []
        for gap, row in sorted(cuts.items()):
            before = cuts.get(gap - 1)
            if before is None:
                continue
            if tap == "dram" and before["observed"] != row["observed"]:
                cursor.append((gap, before["observed"], row["observed"]))
            if bool(before["excess"]) != bool(row["excess"]):
                latency.append((gap, before["excess"], row["excess"]))
        edges.append(dict(shape=shape, phase=phase, tap=tap, cursor=cursor, latency=latency))
    return edges


def crossing_contrasts(packet):
    cells = {(r["shape"], r["gap"], r["phase"], r["tap"]): r for r in packet["rows"]}
    contrasts = []
    for (shape, gap, phase, tap), r in cells.items():
        if not shape.startswith("dma-") or tap == "issue-cut":
            continue
        dry = cells.get(("dry+0", gap, phase, tap))
        store = cells.get(("write-addr+0", gap, phase, tap))
        controls = (r, dry, store)
        matched = (all(controls)
                   and all((c["issue"], c["ri"]) == (gap, r["ri"]) for c in controls)
                   and max(c["age"][0] for c in controls) <= min(c["age"][1] for c in controls))
        contrasts.append(dict(length=r["transfer_bytes"], gap=gap, issue=r["issue"], phase=phase,
                              offer_phase=(phase - r["issue"]) % 6, tap=tap,
                              clocks=r["read_clocks"], gap_plus_clocks=r["issue"] + r["read_clocks"],
                              value=r["value"], matched=matched,
                              dry_clocks=dry["read_clocks"] if dry else None,
                              address_clocks=store["read_clocks"] if store else None))
    return sorted(contrasts, key=lambda r: (r["length"], r["offer_phase"], r["gap"], r["tap"]))


def check_reciprocal(forward, reverse):
    profiles = forward["profile"], reverse["profile"]
    if profiles not in ((12, 13), (0x20, 0x21), (0x22, 0x23), (0x24, 0x25),
                        (0x26, 0x27), (0x28, 0x29), (0x2a, 0x2b), (0x2c, 0x2d),
                        (0x2e, 0x2f), (0x30, 0x31), (0x32, 0x33)):
        raise ValueError("Expected reciprocal DVR1 selectors")
    if (forward["complete"], reverse["complete"]) != (forward["expected"], reverse["expected"]):
        raise ValueError("Incomplete DVR1 release traversal")
    fields = ("shape", "gap", "phase", "tap", "issue", "read_clocks", "prime", "ri", "end_status")
    for a, b in zip(forward["rows"], reversed(reverse["rows"]), strict=True):
        if (any(a[k] != b[k] for k in fields) or (a["tap"] != "issue-cut" and a["observed"] != b["observed"]) or
                max(a["age"][0], b["age"][0]) > min(a["age"][1], b["age"][1])):
            case = tuple(a[k] for k in fields[:4])
            raise ValueError(f"DVR1 reciprocal release mismatch at {case}")
        if ((forward["version"] in (8, 11) and not a["shape"].startswith("dry")) or
                (forward["version"] in (12, 13, 14, 15) and a["shape"].startswith("dma-"))):
            if any(a[k] != b[k] for k in ("end_dram", "end_mem", "end_len")):
                raise ValueError("DVR1 reciprocal terminal cursor or length mismatch")


check_release_reciprocal = check_reciprocal


def summary(packet):
    grouped = defaultdict(list)
    for row in packet["rows"]:
        grouped[row["shape"], row["gap"], row["tap"]].append(row)

    def band(values, hex_value=False):
        values = sorted(set(values))
        if not values:
            return "-"
        render = hex if hex_value else str
        if len(values) <= 3:
            return "/".join(render(value) for value in values)
        return f"{render(values[0])}..{render(values[-1])}"

    print(f'#{packet["id"]}/{packet["profile"]}: {packet["complete"]}/{packet["expected"]}, flags {packet["flags"]:#x}, '
          f'DPC origin {packet["origin"]:#x}, tap {packet["read_pc"]:#x}')
    cuts, taps = grid(packet["version"], packet["profile"])
    names = [ALL_TAPS[tap] for tap in taps[:-1]]
    print("shape             gap  issue   " + " ".join(f"{name + ' (clocks)':<21}" for name in names))
    shapes = shape_names(packet["version"], packet["profile"])
    for shape, gaps in zip(shapes[:len(cuts)], cuts, strict=True):
        for gap in gaps:
            cut = grouped[shape, gap, "issue-cut"]
            if not cut:
                continue
            cells = []
            for tap in names:
                rows = grouped[shape, gap, tap]
                value = band((r["observed"] for r in rows),
                             tap in ("rd-len", "first", "last", "status", "imem", "dpc-status"))
                clocks = band(r["read_clocks"] for r in rows)
                cells.append(f"{value} ({clocks})")
            issue = band(r["issue"] for r in cut)
            print(f"{shape:<16} {gap:4} {issue:>6}   " + " ".join(f"{value:<21}" for value in cells))
    if packet["version"] == 6:
        print("shape            phase tap     changed  settled  idle")
        for edge in packet["edges"]:
            cut = [str(edge.get(k)) if edge.get(k) is not None else "-"
                   for k in ("first_changed", "first_settled", "first_idle")]
            print(f"{edge['shape']:<16} {edge['phase']:5} {edge['tap']:<6}  " + "  ".join(f"{n:>7}" for n in cut))
    if packet["version"] == 8:
        for edge in packet["edges"]:
            print(edge["shape"], edge["phase"], edge["tap"], "cursor edges", edge["cursor"],
                  "latency edges", edge["latency"])
    if packet["version"] in (13, 14):
        for edge in packet["edges"]:
            length = edge["length"] if packet["version"] == 13 else f'{edge["length"]} offset {edge["source_shift"]}'
            print(length, edge["phase"], edge["tap"], "buffered-to-released bracket", edge["bracket"])
    if packet["version"] == 15:
        print(" bytes offer phase  gap issue  tap    clocks gap+clocks  value       nop  addr")
        for r in packet["contrasts"]:
            print(f'{r["length"]:6} {r["offer_phase"]:5} {r["phase"]:5} {r["gap"]:4} {r["issue"]:5} '
                  f'{r["tap"]:>5} {r["clocks"]:7} {r["gap_plus_clocks"]:10} {r["value"]:#010x} '
                  f'{str(r["dry_clocks"]):>4} {str(r["address_clocks"]):>5}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include the raw per-phase rows")
    parser.add_argument("--check", action="store_true", help="require a complete passing console result")
    parser.add_argument("--reciprocal", type=Path, metavar="REVERSE", help="compare matching reciprocal scope selectors")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["version"] == 6:
            packet["edges"] = release_edges(packet)
        if packet["version"] == 8:
            packet["edges"] = continuation_edges(packet)
        if packet["version"] in (13, 14):
            packet["edges"] = local_release_edges(packet)
        if packet["version"] in (10, 11, 12):
            packet["contrasts"] = launch_contrasts(packet)
        if packet["version"] == 15:
            packet["contrasts"] = crossing_contrasts(packet)
        if args.reciprocal:
            check_reciprocal(packet, decode(args.reciprocal.read_bytes()))
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            summary(packet)
        mailbox = packet["mailbox"]
        if args.check and (packet["flags"] or packet["expected"] != packet["complete"] or
                           (packet["version"] == 6 and any(not row["matched"] for row in packet["edges"])) or
                           (packet["version"] in (13, 14) and any(not row["bracketed"] for row in packet["edges"])) or
                           any(not row["matched"] for row in packet.get("contrasts", ())) or
                           (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError("DVR1 SP publication did not pass")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
