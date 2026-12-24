#!/usr/bin/env python3
"""Decode CLS1 cached COP1 pair and train timing, data and tag witnesses."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">34I")
ROW = struct.Struct(">31I")
CYCLE_ROW = struct.Struct(">33I")
QUIET_ROW = struct.Struct(">34I")
GATED_ROW = struct.Struct(">35I")
PATHS = ("lwc1_distinct", "lwc1_same", "lw_distinct", "lw_same", "lwc1_swc1", "swc1_lwc1")
DEVICE = ("status", "cause", "mi", "mi_mask", "busy", "ai_status", "vi_control", "vi_current", "ri")
KEY = ("visit", "path", "loads_or_stores", "operand_stride", "iterations", "first_miss")


def elapsed(opening, closing):
    return (closing - opening) & MASK


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CLS1 header")
    (magic, version, complete, flags, stride, cases, code, opening, body, close, data,
     live, vi_h, vi_v, ai_before, ai_after, *state) = HEADER.unpack_from(raw)
    layout = {2: CYCLE_ROW, 3: QUIET_ROW, 4: GATED_ROW}.get(version, ROW)
    if (magic != 0x434c5331 or version not in (1, 2, 3, 4) or stride != layout.size
            or cases != (44 if version >= 2 else 24)):
        raise ValueError("Invalid CLS1 header")
    rows_expected = 4 * (cases + (4 if version == 4 else 0))
    header_size = HEADER.size + (4 if version >= 3 else 0)
    if complete > rows_expected or len(raw) != header_size + complete * stride:
        raise ValueError("Invalid CLS1 packet length")
    if complete != rows_expected and not flags:
        raise ValueError("Unflagged incomplete CLS1 packet")
    rows = []
    seen = set()
    origin = struct.unpack_from(">I", raw, HEADER.size)[0] if version >= 3 else None
    for record in layout.iter_unpack(raw[header_size:]):
        visit, path, length, pitch, repeats, miss, spaced, failed, op, end, ordered, *witness = record
        if (visit > 1 or path >= len(PATHS) or length not in (2, 4) or pitch not in (4, 16) or
                repeats not in ((1, 2, 32) if version >= 2 else (1, 32)) or miss > 1 or spaced > 1):
            raise ValueError("Invalid CLS1 visit metadata")
        arm = visit, PATHS[path], length, pitch, repeats, bool(miss)
        requested = witness[-1] if version == 4 and miss else None
        if (arm, spaced, requested) in seen:
            raise ValueError("Duplicate CLS1 visit")
        seen.add((arm, spaced, requested))
        exact = {}
        if version >= 2:
            prev, following = witness[16:18]
            start_half, end_half = 1 - elapsed(prev, op), elapsed(end, following)
            exact.update(open_prev=prev, close_next=following,
                         cycles=2 * elapsed(op, end) + end_half - start_half)
        if version >= 3:
            exact.update(cold_age=witness[18],
                         phase=(2 * (elapsed(origin, op) % 3) + start_half) % 6)
        if requested is not None:
            exact["requested"] = requested
            if not failed and exact["phase"] != requested:
                raise ValueError("Cold CLS1 visit missed its requested phase")
        pos = {2: 18, 3: 19, 4: 19}.get(version, 16)
        rows.append(dict(zip(KEY, arm, strict=True)) | dict(
            spaced=bool(spaced), flags=failed, count=[op, end, ordered],
            elapsed=elapsed(op, end), sync_suffix=elapsed(end, ordered),
            operand_pcs=[body + i * 4 * (1 + spaced) for i in range(length)],
            operand_addresses=[data + i * pitch for i in range(4)],
            gpr=witness[:4], fpr=witness[4:8], tag_before=witness[8:12],
            tag_after=witness[12:16], backing=witness[pos:pos + 4], **exact))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags,
                addresses=dict(code=code, open=opening, body=body, close=close, data=data, live=live),
                vi_h=vi_h, vi_v=vi_v, ai_len=[ai_before, ai_after],
                before=dict(zip(DEVICE, state[:9], strict=True)),
                after=dict(zip(DEVICE, state[9:], strict=True)), rows=rows)


def contrasts(report):
    by_visit = {tuple(row[name] for name in KEY) + (row["spaced"], row.get("requested")): row
                for row in report["rows"] if not row["flags"]}
    result = []
    for key, adjacent in by_visit.items():
        if key[-2]:
            continue
        spaced = by_visit.get(key[:-2] + (True, key[-1]))
        if spaced is None:
            continue
        delta = adjacent["elapsed"] - spaced["elapsed"]
        row = dict(zip(KEY, key[:-2], strict=True)) | dict(
            adjacent=adjacent["elapsed"], spaced=spaced["elapsed"], adjacent_minus_spaced=delta,
            adjacent_sync=adjacent["sync_suffix"], spaced_sync=spaced["sync_suffix"])
        if "cycles" in adjacent:
            row.update(cycles=[adjacent["cycles"], spaced["cycles"]], requested=key[-1])
        if row["first_miss"]:
            resident_key = key[:-3] + (False,)
            warm = [by_visit.get(resident_key + (gap, None)) for gap in (False, True)]
            if all(warm):
                row["first_miss_cost"] = [actual["elapsed"] - resident["elapsed"]
                                          for actual, resident in zip((adjacent, spaced), warm, strict=True)]
                row["spacing_interaction"] = row["first_miss_cost"][0] - row["first_miss_cost"][1]
        result.append(row)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = contrasts(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
