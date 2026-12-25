#!/usr/bin/env python3
"""Decode #559 WRF1 status, source-tag, and retirement brackets."""

import argparse
from collections import Counter, defaultdict
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode

HEADER = Struct(">18I")
ROWS = {1: Struct(">ii51I"), 2: Struct(">ii61I")}
STATES = ("status", "sham", "tag", "seeded", "cursor", "dense-tag")
PERIOD = 2979


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def read(path):
    raw = path.read_bytes()
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
        if mailbox["id"] != 559 or mailbox["parameter"] not in (0x4c, 0x50, 0x54) or mailbox["status"]:
            raise ValueError("expected a #559 WRF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRF1 packet")
    header = HEADER.unpack_from(raw)
    layout = ROWS.get(header[1])
    if (header[0] != 0x57524631 or not layout or header[6] != layout.size
            or len(raw) != HEADER.size + layout.size * header[3]):
        raise ValueError("Invalid WRF1 framing")
    return header, list(layout.iter_unpack(raw[HEADER.size:]))


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def offer_age(row):
    # Project from separate coarse BANK brackets, preserving both endpoints.
    base = row[8]
    launch = 2 * delta(row[32], base) + half(row[32:35]) + 7
    before = (-1, 2 * delta(row[12], base) + 1)
    after = (2 * delta(row[14], base) - 1, 2 * delta(row[18], base) + 1)
    lines = round((sum(after) - sum(before)) / (4 * PERIOD))
    if lines <= 4:
        return (launch - 8 * PERIOD - before[1], launch - 8 * PERIOD - before[0])
    return tuple(launch - ((lines - 4) * a + 4 * b) / lines
                 for a, b in zip(reversed(before), reversed(after)))


def global_fit(rows):
    """Use only the BANK samples preceding and following each timed visit."""
    earlier = 53 if len(rows[0]) > 53 else 8
    base = rows[0][earlier]
    limits, cells = [], []
    line = 0
    last = 0
    for row in rows:
        for j in ((53, 8, 14) if earlier == 53 else (8, 14)):
            lo = 2 * delta(row[j], base) - 1
            hi = 2 * delta(row[j + 4], base) + 1
            center = (lo + hi) // 2
            if limits:
                line += (center - last + PERIOD) // (2 * PERIOD)
            if j == 8:
                cells.append(line + 4)
            limits.append((line, lo - 2 * line * PERIOD, hi - 2 * line * PERIOD))
            last = center
    q = 16384
    line, tail_lo, tail_hi = limits[-1]
    first_lo, first_hi = limits[0][1:]
    if not line:
        return [], cells, base, q
    low = q * (tail_lo - first_hi) // line
    high = -(-q * (tail_hi - first_lo) // line)
    candidates = []
    for drift in range(low, high + 1):
        lo = max(a * q - i * drift for i, a, b in limits)
        hi = min(b * q - i * drift for i, a, b in limits)
        if lo <= hi:
            candidates.append((drift, lo, hi))
    return candidates, cells, base, q


def fitted_age(models, line, row, base, q):
    opening = (2 * delta(row[32], base) + half(row[32:35]) + 7 - 2 * line * PERIOD) * q
    return (min(opening - line * slope - hi for slope, _, hi in models) / q,
            max(opening - line * slope - lo for slope, lo, _ in models) / q)


def timing(row, origin):
    opened = row[32:35]
    observed = row[35:38]
    dpc = (2 * ((opened[0] - origin) & 0xffffffff) + half(opened) + 7) % 6
    ref_age = 2 * delta(opened[0], row[29]) + half(opened) - half(row[29:32]) + 7
    shot_age = (row[1] if row[4] == 5 else
                2 * delta(observed[0], opened[0]) + half(observed) - half(opened) - 3)
    shot_duration = 2 * delta(observed[2], observed[0]) - half(observed) - 4
    return dpc, ref_age, shot_age, shot_duration


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="print every raw visit")
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        head, rows = read(args.packet)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"WRF1 /{head[2]:02x} {head[3]}/{head[4]} flags={head[5]:#x} elapsed={head[7]} "
          f"DPC={head[11]:#x} RI={head[12]:#x} VI={tuple(hex(x) for x in head[14:])}")
    if rows and len(rows[0]) > 53:
        print('Pre-anchor spacing Count', Counter(delta(r[8], r[53]) // 16 * 16 for r in rows))
    if head[5]:
        for r in rows[-5:]:
            print(r[:8], 'anchors', r[8:20], 'sampler', r[20:43], 'terminal', r[43:])
    models, cells, base, q = global_fit(rows) if len(rows) > 1 and not head[5] else ([], [], 0, 1)
    if models:
        print(f"Whole-sweep period {PERIOD + models[0][0] / (2*q):.8f}.."
              f"{PERIOD + models[-1][0] / (2*q):.8f} Count, {len(models)} fits")
    stat = defaultdict(Counter)
    status = defaultdict(list)
    tags = defaultdict(Counter)
    interrupt = defaultdict(list)
    cursor = defaultdict(Counter)
    cursor_visits = defaultdict(list)
    for index, row in enumerate(rows):
        offset, tap, phase, bank, kind, flags, seen, old_status = row[:8]
        if flags or kind >= len(STATES):
            continue
        relative = fitted_age(models, cells[index], row, base, q) if models else offer_age(row)
        dpc, ref_age, shot_age, shot_duration = timing(row, head[11])
        if kind < 2:
            outcome = hex(row[38] & ~8)
        elif kind == 4:
            outcome = str(row[38] - head[10])
        else:
            outcome = f"{seen:08x}"
        category = "before" if relative[1] < -90 else "after" if relative[0] > 110 else "edge"
        stat[category, kind, phase, tap][outcome] += 1
        if kind == 0:
            group = category, phase, bank
            lower = shot_age
            upper = 2 * delta(row[37], row[32]) + 1 - half(row[32:35]) - 7
            status[group].append((row[38] >> 4 & 15, lower, upper))
            irq = (delta(row[40], row[32]), delta(row[41], row[32]))
            interrupt[group].append(irq)
        elif kind in (2, 5):
            tags[category, phase, bank, tap][outcome] += 1
        elif kind == 4:
            cursor[category, phase, bank, tap][int(outcome)] += 1
            bracket = (delta(row[40], row[32]), delta(row[41], row[32]))
            cursor_visits[phase, bank, dpc, tap].append((category, int(outcome), bracket, index))
        if args.rows:
            retirement = (f"{delta(row[40], row[32])}..{delta(row[41], row[32])}"
                          if row[25] else "sham")
            print(f"{offset:+4} {tap:+4} {phase} {bank} {dpc} {STATES[kind]:6} {outcome:8} "
                  f"{relative[0]:+6.1f}..{relative[1]:+6.1f} serial={ref_age} tap={shot_age} "
                  f"guard={delta(row[29], row[26])} retire={retirement} close={shot_duration}")
    for key, values in sorted(stat.items()):
        print(key[0], STATES[key[1]], *key[2:], dict(values))
    for group, reads in sorted(status.items()):
        cuts = {}
        for stage in (7, 8, 9):
            old = [lo for value, lo, _ in reads if value < stage]
            new = [hi for value, _, hi in reads if value >= stage]
            if old and new:
                lo, hi = max(old), min(new)
                cuts[stage] = (lo, hi) if lo <= hi else "different apertures"
        irq = interrupt[group]
        print("Status aperture (CPU clocks)", group, cuts,
              "MI.SI (Count)", (min(lo for lo, _ in irq), max(hi for _, hi in irq)))
    for key, values in sorted(tags.items()):
        print("Source ownership", key, dict(values))
    for key, values in sorted(cursor.items()):
        print("Source cursor (bytes)", key, dict(values))
    for key, visits in sorted(cursor_visits.items()):
        quiet = {irq: index for side, step, irq, index in visits if side != "edge" and step == 8}
        for side, step, irq, index in visits:
            if side == "edge" and step == 0 and irq in quiet:
                print(f"Matched cursor contrast at rows {quiet[irq]} and {index}, "
                      f"serial/bank/DPC/tap {key}, shared MI.SI bracket {irq} Count")
    return int(args.check and bool(head[5] or head[3] != head[4] or any(row[5] for row in rows)))


if __name__ == "__main__":
    raise SystemExit(main())
