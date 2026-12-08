#!/usr/bin/env python3
"""Decode paired indexed writeback timing and the backing-neighbor witness."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import VI_NAMES, subtract

MAGIC = 0x44495031
HEADER = struct.Struct(">23I")
TRIAL = struct.Struct(">38I")
BASES = (0x058000, 0x180000)
PHASES, STORES = ("early", "late"), (1, 4)
OBSERVERS, LAYOUTS = ("sham", "marked"), ("clean", "leading", "spaced")
CASES = tuple(product(range(2), BASES, PHASES, STORES, OBSERVERS, LAYOUTS))
FIELDS = ("visit", "base", "phase", "stores", "observer", "layout")
DEVICE_FIELDS = "sp dp ai_len ai_status pi si control horizontal".split()
MARKER, NEIGHBOR = 0x51B784D3, 0x2A806CAF
WITNESS_INDICES = (0, 15, 480)
TIMINGS = ("issue_count", "sync_tail", "through_sync")


def delta(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def quiet(d):
    return (d["sp"] & 0xd == 1 and not d["dp"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3
            and d["control"] == 0x13016 and not d["horizontal"])


def decode(raw):
    if len(raw) != HEADER.size + TRIAL.size * len(CASES):
        raise ValueError(f"Unexpected paired writeback packet size {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (MAGIC, 1, 1):
        raise ValueError("Missing completed paired index writeback packet")
    vi = dict(zip(VI_NAMES, h[9:], strict=True))
    issues = []
    if (h[3:8] != (0, 1, len(CASES), *BASES) or
            [vi[key] for key in ("control", "origin", "h_start", "v_start", "v_sync", "width")] !=
            [0x13016, h[8], 0, 0x002501ff, 525, 320]):
        issues.append(f"Header or video state, {h[5]}/{len(CASES)} rows, result {h[3]:#x}")
    rows = {}
    for index, (key, w) in enumerate(zip(CASES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True)):
        r = dict(zip(FIELDS, key, strict=True))
        visit, base, phase, stores, observer, layout = key
        sequence, failed, restored = w[:3]
        lo, hi, prev, now, start, end, synced, post_lo, post_hi, post_beam = w[3:13]
        before, after = [dict(zip(DEVICE_FIELDS, w[i:i + 8], strict=True)) for i in (22, 30)]
        ages = [delta(start, hi), delta(start, lo)]
        pre_tag = MARKER if observer == "marked" else NEIGHBOR
        writes = {"clean": (), "leading": range(16), "spaced": range(0, 512, 32)}[layout]
        wanted_after = [NEIGHBOR if i in writes else pre_tag for i in WITNESS_INDICES]
        expected_sequence = index + 1 if visit == 0 else len(CASES) + len(CASES) // 2 - index
        fault = []
        if failed or restored != 1 or sequence != expected_sequence:
            fault.append("guest result, restoration or visit order")
        if not quiet(before) or not quiet(after):
            fault.append("idle peripheral guards")
        if (list(w[13:16]) != [pre_tag] * 3 or list(w[16:19]) != wanted_after or any(w[19:22])):
            fault.append("backing neighbors, data, invalidation or guards")
        if (prev & 0x3fe, now & 0x3fe) != (190, 192) or not (
                0 <= ages[0] <= ages[1] <= (128 if phase == "early" else 384)
                and (phase == "early" or ages[0] >= 240)
                and delta(end, start) > 0 and delta(synced, end) >= 0
                and delta(post_lo, synced) >= 0 and delta(post_hi, post_lo) >= 0):
            fault.append("beam or Count bracket")
        r.update(sequence=sequence, failed=failed, issues=fault, restored=bool(restored),
                 edge=[lo, hi], previous=prev, current=now, age=ages,
                 issue=start, issued=end, synced=synced, post_beam=post_beam, post_count=[post_lo, post_hi],
                 issue_count=delta(end, start), sync_tail=delta(synced, end), through_sync=delta(synced, start),
                 neighbor_before=list(w[13:16]), neighbor_after=list(w[16:19]),
                 writeback_errors=w[19], invalid_errors=w[20], guard_errors=w[21],
                 devices_before=before, devices_after=after)
        issues.extend(f"{'/'.join(map(str, key))}: {v}" for v in fault)
        rows[key] = r
    return dict(sha256=sha256(raw).hexdigest(), rows=rows, vi=vi, issues=issues,
                complete=h[5], failed=h[3])


def intersection(rows):
    low = max(r["age"][0] for r in rows)
    high = min(r["age"][1] for r in rows)
    return [low, high] if low <= high and not any(r["issues"] for r in rows) else None


def contrast(kind, rows, signs, *, across_phases=False):
    return dict(kind=kind, keys=[[r[k] for k in FIELDS] for r in rows],
                ages=[r["age"] for r in rows],
                phase_overlap=None if across_phases else intersection(rows),
                signed={m: sum(r[m] * sign for r, sign in zip(rows, signs, strict=True)) for m in TIMINGS})


def comparisons(rows):
    for key in CASES:
        visit, base, phase, stores, observer, layout = key
        row = rows[key]
        base_key = (*key[:-1], "clean")
        clean = rows[base_key]
        if layout == "clean":
            continue
        yield contrast("dirty_minus_clean", (row, clean), (1, -1))
        if layout == "spaced":
            yield contrast("spaced_minus_leading", (row, rows[(*key[:-1], "leading")]), (1, -1))
        toggles = (
            ("four_minus_one", stores == 4, (visit, base, phase, 1, observer)),
            ("high_minus_low", base == BASES[1], (visit, BASES[0], phase, stores, observer)),
            ("marked_minus_sham", observer == "marked", (visit, base, phase, stores, "sham")),
            ("late_minus_early", phase == "late", (visit, base, "early", stores, observer)),
        )
        for kind, enabled, other in toggles:
            if enabled:
                yield contrast(kind, (row, clean, rows[(*other, layout)], rows[(*other, "clean")]),
                               (1, -1, -1, 1), across_phases=kind == "late_minus_early")


def native_comparisons(rows, reference):
    for key in CASES:
        tested, physical = rows[key], reference[key]
        yield contrast("sample_residual", (tested, physical), (1, -1))
        if key[-1] != "clean":
            clean_key = (*key[:-1], "clean")
            yield contrast("surcharge_residual", (tested, rows[clean_key], physical, reference[clean_key]),
                           (1, -1, -1, 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    d = decode(args.packet.read_bytes())
    rows = d.pop("rows")
    d["samples"] = list(rows.values())
    d["comparisons"] = list(comparisons(rows))
    d["references"] = []
    for path in args.reference:
        other = decode(path.read_bytes())
        if other["issues"]:
            raise ValueError(f"{path}: invalid reference")
        d["references"].append(dict(sha256=other["sha256"], comparisons=list(native_comparisons(rows, other["rows"]))))
    print(json.dumps(d, indent=2))
    if args.check and d["issues"]:
        parser.exit(1, "\n".join(d["issues"]) + "\n")


if __name__ == "__main__":
    main()
