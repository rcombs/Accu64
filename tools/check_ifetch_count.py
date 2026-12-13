#!/usr/bin/env python3
"""Decode the Count publication scope without dropping out-of-band samples."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">46I")
ROW = struct.Struct(">30I")
PHASES = range(6)
GAPS = (0, 1, 3)
MODES = ("warm", "uncached", "cold_successor")
KEYS = tuple(product(range(2), PHASES, GAPS, MODES))
ROWS_PER_VISIT = len(KEYS) // 2
METRICS = ("entry", "inner", "return", "outer", "outer_cpu_clocks")


def signed(new, old):
    return ((new - old + 0x80000000) & 0xffffffff) - 0x80000000


def common(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def outer_phases(stamps):
    a, b = (signed(stamps[i], stamps[i - 1]) for i in (1, 2))
    c, d = (signed(stamps[i], stamps[i - 1]) for i in (4, 5))
    if a not in (1, 2) or b not in (2, 3) or a + b != 4 or c not in (1, 2) or d not in (1, 2) or c + d != 3:
        return None, None, None
    return a - 1, c - 1, 2 * signed(stamps[3], stamps[2]) + c - a


def compare(a, b):
    return dict(opening=common(a["opening"], b["opening"]),
                start_half_matches=a["start_half"] is not None and a["start_half"] == b["start_half"],
                end_half_matches=a["end_half"] is not None and a["end_half"] == b["end_half"],
                delta={metric: a[metric] - b[metric] if a[metric] is not None and b[metric] is not None else None
                       for metric in METRICS})


def decode(raw):
    if len(raw) != HEADER.size + len(KEYS) * ROW.size:
        raise ValueError(f"Unexpected UCP1 size {len(raw)}")
    header = HEADER.unpack_from(raw)
    magic, version, ready, errors, tv, ram, completed, _ = header[:8]
    initial, final, origin, target, recoveries, guards = header[8:14]
    vi, before, after = header[14:28], header[28:36], header[36:44]
    if (magic, version, ready, tv, ram, origin, target) != (0x55435031, 1, 1, 1, 0x800000, 0x20fa80, 0x80764000):
        raise ValueError("Unexpected UCP1 header")
    rows = {}
    for key, words in zip(KEYS, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        visit, phase, gap, mode = key
        stamps = words[:6]
        first, second, early, late, tag = words[6:11]
        before_tags, after_tags = words[11:13], words[13:15]
        elo, ehi, prior, current, deadline, stopped, beam = words[15:22]
        ri_before, during, ri_after, pause, resume, recovery, seq, err = words[22:]
        start, stop = stamps[2:4]
        start_half, stop_half, cycles = outer_phases(stamps)
        axis = (phase * len(GAPS) + GAPS.index(gap)) * len(MODES) + MODES.index(mode)
        seq_expected = axis + 1 if not visit else 2 * ROWS_PER_VISIT - axis
        if seq not in (0, seq_expected):
            raise ValueError(f"{key}: incorrect visit order {seq}")
        rows[key] = dict(key=key, seq=seq, errors=err, edge=(elo, ehi, prior, current),
                         deadline=deadline, stopped=stopped, beam_after=beam,
                         stamps=stamps, first=first, second=second, early=early, late=late, tag=tag,
                         tags_before=before_tags, tags_after=after_tags,
                         ri=(ri_before, during, ri_after), refresh_bracket=(pause, resume),
                         recovery=recovery, refresh_window=signed(resume, pause),
                         opening=(signed(start, ehi), signed(start, elo)),
                         start_half=start_half, end_half=stop_half, outer_cpu_clocks=cycles,
                         entry=signed(first, start), inner=signed(second, first),
                         return_=signed(stop, second), outer=signed(stop, start))
        rows[key]["return"] = rows[key].pop("return_")
    controls = [dict(key=key, **compare(sample, rows[(*key[:-1], "warm")]))
                for key, sample in rows.items() if key[-1] != "warm"]
    gaps = [dict(key=key, **compare(sample, rows[(key[0], key[1], 0, key[3])]))
            for key, sample in rows.items() if key[2]]
    return dict(sha256=sha256(raw).hexdigest(), errors=errors, completed=completed,
                ri=(initial, final), vi=vi, devices=(before, after), recoveries=recoveries,
                guards=guards, rows=list(rows.values()), fetch_minus_warm=controls,
                gap_minus_immediate=gaps)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", action="append", type=Path, default=[])
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require the guest checks and complete packet")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["against"] = {}
    for path in args.reference:
        reference = decode(path.read_bytes())
        report["against"][reference["sha256"]] = [
            dict(key=x["key"], **compare(x, y)) for x, y in zip(report["rows"], reference["rows"], strict=True)]
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{len(KEYS)} Count publication arms, guest errors {report['errors']:#x}")
    if args.check and (report["errors"] or report["completed"] != len(KEYS) or
                       any(row["errors"] or not row["seq"] for row in report["rows"])):
        parser.exit(1, "Guest Count publication checks failed\n")


if __name__ == "__main__":
    main()
