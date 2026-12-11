#!/usr/bin/env python3
"""Decode #1498 SRV1 and compare one dirty donor eviction with SP visibility."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_sp_cache_conflict import delta, difference
from check_sp_cache_refill import OLD, NEW

DEADLINES = (176, 208, 216, 224, 228, 232, 236, 240, 244, 248,
             252, 256, 260, 264, 268, 272, 276, 280, 288, 304, 336)
MODES = ("donor-clean", "donor-dirty", "disjoint-clean", "disjoint-dirty", "cursor")
HEADER, ROW = struct.Struct(">16I"), struct.Struct(">50I")
TOTAL = 2 * len(DEADLINES) * len(MODES)
SV_CURSOR_INDEX = len(MODES) - 1
TERMINAL = ("status", "pc", "raw_mi", "ack_mi", "first_busy", "busy_reads",
            "rsp_mem", "rsp_dram", "rsp_len", "cpu_mem", "cpu_dram", "cpu_len")


def relative(window, release):
    return [delta(window[0], release[1]), delta(window[1], release[0])]


def decode(raw):
    if len(raw) != HEADER.size + TOTAL * ROW.size:
        raise ValueError("Invalid SRV1 packet size")
    (magic, stride, count, done, failed, source, target, other,
     prior, local, length, rsp_delay, cpu_pc, vi_control, vi_h, vi_v) = HEADER.unpack_from(raw)
    if ((magic, stride, count, source, target, other, local, length, rsp_delay) !=
            (0x53525631, ROW.size, TOTAL, 0x1ae000, 0x1b0000, 0x1b2000, 0x380, 320, 88)
            or done > count or prior != source - 0x1000 + 8 or cpu_pc & 3
            or not 0x801b8000 <= cpu_pc < 0x801c0000):
        raise ValueError("Invalid SRV1 header")
    arms = tuple(product(range(len(DEADLINES)), range(len(MODES))))
    expected = [(v, p, m) for v in range(2) for p, m in (arms if v == 0 else arms[::-1])]
    rows = []
    for i, (visit, phase, mode) in enumerate(expected[:done]):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        if w[:4] != (visit, phase, DEADLINES[phase], mode):
            raise ValueError(f"Unexpected SRV1 visit or phase at row {i}")
        release, access, irq = w[8:10], w[10:12], w[15:17]
        copied = list(w[37:41])
        row = dict(visit=visit, phase=phase, delay=w[2], mode=MODES[mode], errors=w[4],
                   prior_cursor=w[5], tag_before=w[6], tag_after=w[7],
                   release=release, access=access, irq=irq, value=w[12], cause_before=w[13], cause_after=w[14],
                   terminal=dict(zip(TERMINAL, w[17:29], strict=True)),
                   donor_before=list(w[29:33]), donor_after=list(w[33:37]), copied=copied,
                   disjoint_before=list(w[41:45]), disjoint_after=list(w[45:49]), guards=w[49],
                   opening=relative((access[0], access[0]), release), aperture=relative(access, release),
                   duration=delta(access[1], access[0]), release_to_irq=relative(irq, release) if irq[1] else None,
                   pattern="".join("N" if word == NEW + j else "O" if word == OLD + j else "?"
                                   for j, word in enumerate(copied)))
        if mode == SV_CURSOR_INDEX:
            row["cursor_bytes"] = w[12] - source if w[12] != prior else None
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), count=done, total=count, failed=failed, source=source,
                target=target, disjoint=other, prior_cursor=prior, local=local, length=length,
                rsp_delay=rsp_delay, cpu_pc=cpu_pc, vi=dict(control=vi_control, h_start=vi_h, v_start=vi_v),
                rows=rows)


def span_pair(before, after):
    """Bounds from separate visits, allowing either bound to be absent."""
    return [before["aperture"][0] if before else None, after["aperture"][1] if after else None]


def ordered_samples(rows, earlier, later):
    low = max((r for r in rows if earlier(r)), key=lambda r: r["aperture"][0], default=None)
    high = min((r for r in rows if later(r)), key=lambda r: r["aperture"][1], default=None)
    return dict(last_earlier=low, first_later=high, bounds=span_pair(low, high),
                interleaved=bool(low and high and low["delay"] > high["delay"]))


def compare(a, b):
    overlap = max(a["opening"][0], b["opening"][0]) <= min(a["opening"][1], b["opening"][1])
    return dict(openings_intersect=overlap, opening_delta=difference(a["opening"], b["opening"]),
                access_duration=a["duration"] - b["duration"],
                irq_delta=difference(a["release_to_irq"], b["release_to_irq"])
                if a["release_to_irq"] is not None and b["release_to_irq"] is not None else None)


def key(row):
    return row["visit"], row["phase"], row["mode"]


def comparisons(report, references):
    rows = {key(r): r for r in report["rows"]}
    cursor = []
    visibility = []
    pairs = []
    for visit in range(2):
        def select(mode):
            return [r for r in report["rows"] if r["visit"] == visit and r["mode"] == mode and not r["errors"]]

        taps = select("cursor")
        site = select("donor-dirty")
        first = ordered_samples(taps, lambda r: not r["cursor_bytes"], lambda r: bool(r["cursor_bytes"]))
        cursor.append(dict(visit=visit, **first))
        for r in site:
            # Cursor visits have their own apertures. A bracket is evidence of
            # public progress and does not time the DMA's source-data sample.
            lo, hi = first["bounds"]
            r["lw_relative_to_cursor"] = [r["aperture"][0] - hi if hi is not None else None,
                                         r["aperture"][1] - lo if lo is not None else None]
        for j in range(4):
            visibility.append(dict(visit=visit, word=j,
                                   **ordered_samples(site, lambda r: r["pattern"][j] == "N",
                                                     lambda r: r["pattern"][j] == "O")))
        for phase in range(len(DEADLINES)):
            for a, b in (("donor-dirty", "donor-clean"), ("disjoint-dirty", "disjoint-clean"),
                         ("donor-dirty", "disjoint-dirty"), ("donor-clean", "disjoint-clean")):
                left, right = rows.get((visit, phase, a)), rows.get((visit, phase, b))
                if left and right:
                    pairs.append(dict(visit=visit, phase=phase, modes=[a, b], **compare(left, right)))

    cross = []
    for ref in references:
        cross.append(dict(sha256=ref["sha256"], rows=[
            dict(key=key(old), pattern=[rows[key(old)]["pattern"], old["pattern"]], **compare(rows[key(old)], old))
            for old in ref["rows"] if key(old) in rows]))
    return dict(first_public_advance=cursor, word_transitions=visibility, controls=pairs,
                capture_minus_reference=cross)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        result["comparisons"] = comparisons(result, [decode(path.read_bytes()) for path in args.reference])
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n")
        print(f"{result['count']}/{result['total']} visits, guest flags {result['failed']:#x}")
        return bool(result["count"] != result["total"] or result["failed"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
