#!/usr/bin/env python3
"""Decode the #2676 MID1 MI mask-to-Cause.IP2 sweep."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s23I")
ROW = struct.Struct(">8B24I")
FIXTURE = struct.Struct(">8I")
TAPS = tuple(range(1, 17)) + (18, 20, 22, 24, 32, 48, 64, 65, 66)
COMPACT = (11, 12, 13, 65, 66)
SHAM = 65
PRESSURE = 66
IP2 = 0x400
BASE_CYCLES = 69


def elapsed(start, end):
    return (end - start) & 0xffffffff


def cycles(stamp):
    s0, s1, open_, close, s4, s5 = stamp
    a, b = elapsed(s0, s1), elapsed(s1, open_)
    c, d = elapsed(close, s4), elapsed(s4, s5)
    if not (a in (1, 2) and b in (2, 3) and a + b == 4 and c in (1, 2) and d in (1, 2) and c + d == 3):
        return None
    return 2 * elapsed(open_, close) + c - a


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated MID1 header")
    (magic, version, stride, count, expected, flags, profile, duration, code, launch, issue,
     origin, reference, mask_saved, mask_restored, status, initial_mi, final_mi, vi_control,
     horizontal, vertical, cart, source, dest) = HEADER.unpack_from(raw)
    offset = HEADER.size + (FIXTURE.size if version == 2 else 0)
    if (magic != b"MID1" or version not in (1, 2) or stride != ROW.size or profile not in range(5)
            or reference not in (0, 1) or count > expected or len(raw) != offset + count * stride):
        raise ValueError("invalid MID1 header or row count")
    fixture = FIXTURE.unpack_from(raw, HEADER.size) if version == 2 else ()
    if profile == 3:
        order = [(0, 1, age, 3, 0, active, PRESSURE) for age, active in product(range(256), range(2))]
    elif profile == 4:
        order = [(0, 1, age, phase, 0, active, PRESSURE)
                 for age, phase, active in product(range(48), range(6), range(2))]
    elif profile:
        control = [(age, phase, clear, active, tap) for age, clear, phase, tap, active in
                   product(range(2), range(2), range(6), TAPS, range(2))]
        order = [(0, profile - 1, *case) for case in control] + [(1, profile - 1, *case) for case in reversed(control)]
    elif version == 1:
        order = [(0, device, 0, 3, clear, active, tap)
                 for device, clear, tap, active in product(range(2), range(2), (1, 12, 24, 64, 65, 66), range(2))]
    else:
        order = [(0, device, 0, phase, clear, active, tap)
                 for device, clear, phase, tap, active in product(range(2), range(2), (0, 1), COMPACT, range(2))]
    if expected != len(order):
        raise ValueError("unknown MID1 schedule")
    rows = []
    for i, fields in enumerate(ROW.iter_unpack(raw[offset:])):
        visit, device, age, phase, clear, active, tap, bad = fields[:8]
        if fields[:7] != order[i]:
            raise ValueError(f"unexpected MID1 visit {i}")
        (edge_lo, edge_hi, ri, launch_lo, launch_hi, early_status, early_cursor,
         a, b, c, d, e, f, value, late_status, late_cursor,
         prior_raw, prior_mask, prior_cause, raw_mi, mask, cause, terminal, ri_after) = fields[8:]
        stamps = (a, b, c, d, e, f)
        rows.append(dict(
            order=visit, device=device, age=age, phase=phase, clear=bool(clear), active=bool(active), tap=tap, flags=bad,
            cycles=cycles(stamps), realized_phase=2 * (elapsed(origin, c) % 3) + elapsed(a, b) - 1,
            stamps=stamps, edge=[edge_lo, edge_hi], launch=[launch_lo, launch_hi],
            opening=[elapsed(edge_hi, c), elapsed(edge_lo, c)], offer_age=elapsed(launch_lo, c),
            value=value, new=bool(value & IP2) != bool(clear) if tap != PRESSURE else None,
            early=[early_status, early_cursor], late=[late_status, late_cursor], ri=[ri, ri_after],
            before=dict(raw=prior_raw, mask=prior_mask, cause=prior_cause),
            after=dict(raw=raw_mi, mask=mask, cause=cause), end=terminal,
        ))
    return dict(count=count, expected=expected, flags=flags, profile=profile, elapsed=duration,
                code=code, launch=launch, issue=issue, reference=reference, origin=origin,
                mask=[mask_saved, mask_restored], mi=[initial_mi, final_mi], cpu_status=status,
                vi=[vi_control, horizontal, vertical], source=source, dest=dest, cart=cart, rows=rows,
                domain=fixture[:4], ages=[fixture[4:6], fixture[6:8]])


def cohorts(rows):
    groups = defaultdict(dict)
    for r in rows:
        label = tuple(r[x] for x in ("order", "device", "age", "phase", "clear", "active"))
        groups[label][r["tap"]] = r
    return groups


def bracket(rows):
    early = [tap for tap, r in rows.items() if tap < SHAM and not r["new"]]
    late = [tap for tap, r in rows.items() if tap < SHAM and r["new"]]
    return (max(early) if early else None, min(late) if late else None)


def contrasts(rows):
    groups = cohorts(rows)
    for label, parked in groups.items():
        if label[-1] or label[:-1] + (True,) not in groups:
            continue
        busy = groups[label[:-1] + (True,)]
        matched = sum(not (row["flags"] or busy[tap]["flags"])
                      and row["ri"][0] == busy[tap]["ri"][0]
                      and max(row["opening"][0], busy[tap]["opening"][0])
                      <= min(row["opening"][1], busy[tap]["opening"][1])
                      for tap, row in parked.items() if tap in busy)
        before, after = bracket(parked), bracket(busy)
        shifts = ([after[0] - before[1], after[1] - before[0]]
                  if None not in (*before, *after) else None)
        pressure = None
        if PRESSURE in parked and PRESSURE in busy:
            old, new = parked[PRESSURE]["cycles"], busy[PRESSURE]["cycles"]
            if old is not None and new is not None:
                pressure = new - old
        visit, device, age, phase, clear, _ = label
        yield dict(visit=visit, device=device, age=age, phase=phase, clear=clear,
                   parked=before, busy=after, matched=matched, expected=len(parked),
                   first_new_shift=None if shifts is None else after[1] - before[1],
                   shift_interval=shifts, pressure=pressure)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include every raw sample and realized phase")
    parser.add_argument("--check", action="store_true", help="require a complete packet with no guest functional errors")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    paired = list(contrasts(p["rows"]))
    if args.json:
        print(json.dumps(dict(p, contrasts=paired), indent=2))
    else:
        print(f"MID1 {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, reference {p['reference']}")
        signed = [x["first_new_shift"] for x in paired if x["first_new_shift"] is not None]
        if signed:
            count = sum(x["matched"] for x in paired)
            print(f"{count}/{sum(x['expected'] for x in paired)} matched openings. "
                  f"First-new shifts {min(signed):+d}..{max(signed):+d} CPU clocks.")
        for r in [x for x in p["rows"] if x["flags"]][:16]:
            print(f"flags {r['flags']:#x} order {r['order']} engine {r['device']} active {int(r['active'])} "
                  f"age {r['age']} phase {r['phase']} realized {r['realized_phase']} clear {int(r['clear'])} "
                  f"tap {r['tap']} age {r['offer_age']}")
        summary = defaultdict(list)
        for label, rows in cohorts(p["rows"]).items():
            _, device, age, phase, clear, active = label
            lo, hi = bracket(rows)
            summary[device, age, phase, clear, active].append(
                (lo, hi, rows.get(SHAM, {}).get("cycles"), rows.get(PRESSURE, {}).get("cycles")))
        for (device, age, phase, clear, active), values in sorted(summary.items()):
            print(f"{'SP' if not device else 'PI'} {'busy' if active else 'parked':>6} "
                  f"age {age} phase {phase} {'clear' if clear else 'set':>5} "
                  f"(last-old, first-new, sham, pressure) {sorted(set(values), key=repr)}")
    return int(args.check and (p["flags"] or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
