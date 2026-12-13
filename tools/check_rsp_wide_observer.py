#!/usr/bin/env python3
"""Decode #1434 WIO1 register-only samples and compare intersecting launches."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from check_rsp_wide_imem import decode_context, delta, overlaps, subtract

HEADER = struct.Struct(">12I")
TRIAL = struct.Struct(">63I")
ARMS = ("quiet", "count", "sp-status", "dpc-status")
SAMPLES = ("release_lo", "release_hi", "irq_lo", "irq_hi", "cause",
           "busy_lo", "busy_hi", "first_open", "last_open", "last_close",
           "values_or", "first_value", "last_value", "reads", "max_gate_delay", "end", "release_line",
           "beam_previous", "beam_line", "beam_lo", "beam_hi")


def window(row, lo, hi):
    time = row["sample"]
    return [delta(time[lo], row["release"][1]), delta(time[hi], row["release"][0])]


def decode(raw):
    magic, stride, total, done, failed, local, length, page, pc, line, code, horizon = HEADER.unpack_from(raw)
    if (magic != 0x57494f31 or stride != TRIAL.size or total != 56 or done > total
            or len(raw) != HEADER.size + total * stride or page & 0x7ff or code & 31
            or (local, length, line, horizon) != (0x1080, 0xf80, 192, 1280)):
        raise ValueError("Invalid WIO1 header")
    rows = []
    for i in range(done):
        entry = TRIAL.unpack_from(raw, HEADER.size + i * stride)
        kind, period = entry[:2]
        ctx = entry[2:42]
        visit, step = divmod(i, 14)
        step = 13 - step if visit & 1 else step
        phase, arm = divmod(step, 7)
        expect_kind = 1 + (arm - 1) % 3 if arm else 0
        expect_period = (40 if arm < 4 else 80) if arm else 0
        if (kind, period, ctx[0], ctx[1], ctx[3], ctx[4]) != (
                expect_kind, expect_period, visit, phase, page + (0x330, 0x380)[phase],
                512 if visit < 2 else 896):
            raise ValueError("Unexpected WIO1 visit order, source or beam gate")
        row = decode_context(ctx)
        sample = dict(zip(SAMPLES, entry[42:], strict=True))
        row.update(observer=ARMS[kind], period=period, sample=sample)
        if sample["cause"] & 0x400:
            row["release_to_ip2"] = window(row, "irq_lo", "irq_hi")
        if sample["busy_lo"] and sample["busy_hi"]:
            row["release_to_busy_clear"] = window(row, "busy_lo", "busy_hi")
        if sample["reads"]:
            row["read_openings"] = window(row, "first_open", "last_open")
            row["last_read"] = window(row, "last_open", "last_close")
        rows.append(row)
    return dict(sha256=hashlib.sha256(raw).hexdigest(), count=done, failed=failed, local=local, length=length,
                page=page, terminal_pc=pc, halfline=line, code=code, window=horizon, rows=rows)


def signed(a, b):
    common = (a["release_line"] & 0x3fe) == (b["release_line"] & 0x3fe)
    common &= overlaps(a["release_age"], b["release_age"])
    out = dict(release_overlap=common)
    if common:
        out["work"] = a["final"]["work"] - b["final"]["work"]
        for key in ("release_to_ip2", "release_to_busy_clear"):
            if key in a and key in b:
                out[key] = subtract(a[key], b[key])
    return out


def visit_key(row):
    return row["visit"], row["phase"], row["observer"], row["period"]


def contrasts(result, references):
    rows = {visit_key(row): row for row in result["rows"]}
    paired = []
    for (v, phase, mode, period), a in rows.items():
        if mode == "quiet":
            continue
        controls = [("quiet", 0)] if mode == "count" else [("quiet", 0), ("count", period)]
        if mode == "sp-status":
            controls.append(("dpc-status", period))
        if period == 40:
            controls.append((mode, 80))
        for control, pace in controls:
            b = rows.get((v, phase, control, pace))
            if b:
                paired.append(dict(visit=v, phase=phase, observer=mode, period=period,
                                   control=control, control_period=pace, **signed(a, b)))
    by_reference = []
    for ref in references:
        residuals = []
        for b in ref["rows"]:
            v, phase, mode, period = visit_key(b)
            a = rows.get((v, phase, mode, period))
            if a:
                residuals.append(dict(visit=v, phase=phase, observer=mode, period=period, **signed(a, b)))
        by_reference.append(dict(sha256=ref["sha256"], residuals=residuals))
    return dict(paired=paired, capture_minus_reference=by_reference)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    result["comparisons"] = contrasts(result, [decode(path.read_bytes()) for path in args.reference])
    print(json.dumps(result, indent=2))
    return int(args.check and bool(result["failed"] or result["count"] != 56))


if __name__ == "__main__":
    raise SystemExit(main())
