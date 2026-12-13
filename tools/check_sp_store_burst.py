#!/usr/bin/env python3
"""Decode the paired cached-issuer SP store burst scope."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_sp_cpu_timing import MASK, range_of

VISITS, VARIANTS = 4, 8
STORE, SEQUENTIAL, IMEM, READ, GAP = (1 << bit for bit in range(5))
LENGTHS = tuple(range(1, 11)) + (16, 32)
READ_LENGTHS = (1, 5, 6, 8, 10, 32)
GAPS = (0, 2, 4, 8, 16)
PROFILES = (tuple((0, length, 0) for length in LENGTHS)
            + tuple((READ, length, 0) for length in READ_LENGTHS)
            + tuple((GAP, length, gap) for length, gap in product(range(4, 10), GAPS)))
ARMS = VARIANTS * len(PROFILES)
STAMP = "early start issue read synced tail gap_start gap_end value".split()
DEVICE = ("sp full busy pc mi dp_start dp_end dp_current dp_status vi_control beam h_start v_start "
          "ai_control ai_len ai_status pi si refresh cp0").split()
MEASURES = ("issue", "read", "sync_tail", "through_read", "through_sync", "sync_clocks")
HEADER, ROW = Struct(">50I"), Struct(">21I")
GUARD, TAG, WORD = 0xb19c724d, 0x9d0130a7, 0x5a37c498


def elapsed(end, start):
    return (end - start) & MASK


def quiet(s):
    return (s["sp"] & 0xd == 1 and not (s["full"] | s["busy"]) and not s["mi"] & 0x37
            and not s["dp_status"] & 0x742 and not s["cp0"] & 1
            and not s["vi_control"] & 3 and not s["h_start"] and s["v_start"] == 0x03ff0000
            and not (s["ai_control"] & 1 or s["ai_len"] or s["ai_status"] & 0xc0000000)
            and not (s["pi"] | s["si"]) & 3)


def compare_visits(rows):
    keyed = {(r["visit"], r["flags"], r["writes"], r["gap"]): r for r in rows}
    pairs = {}
    for flags, length, gap in PROFILES:
        for stride, bank in product((0, SEQUENTIAL), (0, IMEM)):
            kind = flags | stride | bank
            deltas = []
            for visit in range(VISITS):
                sham = keyed.get((visit, kind, length, gap))
                store = keyed.get((visit, kind | STORE, length, gap))
                if sham is None or store is None:
                    continue
                deltas.append(dict(visit=visit, sham_sequence=sham["sequence"], store_sequence=store["sequence"],
                                   **{name: store["ticks"][name] - sham["ticks"][name] for name in MEASURES}))
            pairs[kind, length, gap] = deltas
    return pairs


def summarize_pairs(pairs):
    results = []
    for (kind, length, gap), deltas in pairs.items():
        if len(deltas) != VISITS:
            continue
        case = "gap" if kind & GAP else "readback" if kind & READ else "dense"
        record = dict(case=case, bank="imem" if kind & IMEM else "dmem",
                      addressing="sequential" if kind & SEQUENTIAL else "same", writes=length, gap=gap,
                      signed={name: range_of([pair[name] for pair in deltas]) for name in MEASURES},
                      visits=deltas)
        base_kind = kind if kind & GAP else kind & ~READ
        control = pairs.get((base_kind, length, 0), [])
        if case != "dense" and len(control) == VISITS:
            record["versus_control"] = {
                name: range_of([pair[name] - base[name] for pair, base in zip(deltas, control, strict=True)])
                for name in MEASURES
            }
        results.append(record)
    return results


def decode(raw):
    if len(raw) != HEADER.size + VISITS * ARMS * ROW.size:
        raise ValueError(f"Unexpected SP burst packet size {len(raw)}")
    magic, version, ready, failed, complete, tv, code, image_bytes, visits, arms, *devices = HEADER.unpack_from(raw)
    if (magic, version, ready, tv, code, image_bytes, visits, arms) != (
            0x53574231, 2, 1, 1, 0x1a0200, 0x200, VISITS, ARMS):
        raise ValueError("Unexpected SP burst header or measured code placement")
    before = dict(zip(DEVICE, devices[:len(DEVICE)], strict=True))
    after = dict(zip(DEVICE, devices[len(DEVICE):], strict=True))
    issues = []
    if complete != VISITS * ARMS:
        issues.append(f"completed {complete} of {VISITS * ARMS}")
    if (not quiet(before) or not quiet(after) or
            any(before[field] != after[field] for field in ("sp", "pc", "dp_start", "dp_end", "dp_current")) or
            (before["refresh"] ^ after["refresh"]) & ~0x10000):
        issues.append("quiet device state or changed SP PC/RDP cursor")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, ARMS)
        sequence, flags, address, length, gap = w[:5]
        if not sequence:
            continue
        profile, variant = divmod(slot, VARIANTS)
        mode, expected_length, expected_gap = PROFILES[profile]
        expected_flags = mode | variant
        want_sequence = visit * ARMS + (ARMS - slot if visit & 1 else slot + 1)
        wanted_address = 0xa4000a00 + (0x1000 if expected_flags & IMEM else 0)
        label = f"{visit}/{slot}"
        if (sequence, flags, address, length, gap) != (
                want_sequence, expected_flags, wanted_address, expected_length, expected_gap):
            issues.append(f"{label}: sweep order, address or schedule")
        stamp = dict(zip(STAMP, w[5:14], strict=True))
        sp0, sp1, first, last, guard0, guard1, bad = w[14:]
        words = length if flags & SEQUENTIAL else 1
        expected_first = WORD if flags & STORE else TAG
        expected_last = WORD if flags & STORE else TAG ^ (words - 1)
        if ((first, last, guard0, guard1, bad) != (expected_first, expected_last, GUARD, GUARD, 0)
                or stamp["value"] != (expected_last if flags & READ else 0)):
            issues.append(f"{label}: data, readback or guards")
        if sp0 != sp1 or sp0 & 0xd != 1:
            issues.append(f"{label}: SP state")
        open_ticks = elapsed(stamp["start"], stamp["early"])
        end_half = elapsed(stamp["tail"], stamp["synced"])
        open_half = 3 - open_ticks
        issue = elapsed(stamp["issue"], stamp["start"])
        read = elapsed(stamp["read"], stamp["issue"])
        sync_tail = elapsed(stamp["synced"], stamp["read"])
        gap_ticks = elapsed(stamp["gap_end"], stamp["gap_start"])
        if (open_half not in (0, 1) or end_half not in (0, 1) or not 0 < issue < 4096
                or read >= 4096 or sync_tail >= 4096
                or (not 1 + gap // 2 <= gap_ticks <= 2 + gap // 2 if flags & GAP else stamp["gap_start"] or stamp["gap_end"])):
            issues.append(f"{label}: Count brackets")
        ticks = dict(issue=issue, read=read, sync_tail=sync_tail, through_read=issue + read,
                     through_sync=issue + read + sync_tail, gap=gap_ticks,
                     sync_clocks=2 * (issue + read + sync_tail) + end_half - open_half)
        rows.append(dict(visit=visit, sequence=sequence, flags=flags, address=address, writes=length, gap=gap,
                         stamp=stamp, halves=[open_half, end_half], ticks=ticks, sp=[sp0, sp1],
                         first=first, last=last, guards=[guard0, guard1], bad_words=bad))
    return dict(sha256=sha256(raw).hexdigest(), flags=failed, complete=complete, before=before, after=after,
                issues=issues, rows=rows, contrasts=summarize_pairs(compare_visits(rows)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require both the guest and decoded checks")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")
    if args.summary:
        del result["rows"]
    print(json.dumps(result, indent=2))
    return int(args.check and bool(result["issues"] or result["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
