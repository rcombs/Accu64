#!/usr/bin/env python3
"""Verify the fixed-aperture store packet and report signed matched Count contrasts."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_zero_phase import elapsed, intersects

HEADER = struct.Struct(">25I")
ROW = struct.Struct(">55I")
GATES = {"closed": 0, "visible": 0x006c02ec}
AGES = (192, 1632)
STATES = ("warm", "clean", "dirty")
ORIGINS = (0, 8)
SHAPES = ("strided", "packed")
TAILS = ("sync", "ordered")
CASES = tuple(product(range(2), GATES, AGES, STATES, ORIGINS, SHAPES, TAILS))
METRICS = ("issue", "tail", "through_tail")
DEVICES = ("sp", "dpc", "dp_start", "dp_end", "dp_current", "dp_clock", "dp_cmd",
           "dp_pipe", "ai_len", "ai_status", "pi", "si", "mi")
ORDER_TAG = 0x6d2190ab
VI_WINDOW = 0x002501ff


def quiet(d):
    return (d["sp"] & 0xd == 1 and not d["dpc"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3)


def alias_word(word):
    return 0xa7914bc3 ^ (word * 0x10405)


def decode(raw):
    if len(raw) != HEADER.size + len(CASES) * ROW.size or raw[:4] != b"SSV1":
        raise ValueError(f"Invalid strided-store packet size or magic ({len(raw)} bytes)")
    _, version, ready, failed, tv, complete, target, alias, screen, ordered, line, *video = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, complete, line) != (1, 1, 0, 1, len(CASES), 384)
            or target != ordered + 0x2000 or alias != target + 0x2000 or not target or not screen
            or (video[0], video[1], video[2], video[6], video[7], video[8], video[9], video[10])
            != (0x13016, screen, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failure = [(key, w[1]) for key, w in zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True) if w[1]]
        raise ValueError(f"Guest setup or guard mask {failed:#x}, {complete}/{len(CASES)} complete, {failure[:8]}")
    rows = []
    for i, (key, w) in enumerate(zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)):
        visit, mode, age, state, origin, shape, tail = key
        per_visit = len(CASES) // 2
        seq = i + 1 if visit == 0 else 3 * per_visit - i
        lines = 384 + bool(origin)
        kernel = 0 if shape == "strided" else 1 + bool(origin)
        if w[:13] != (seq, 0, GATES[mode], GATES[mode], 0, 0, 0, age, lines, STATES.index(state),
                      kernel, TAILS.index(tail), origin):
            raise ValueError(f"{key}: command schedule, gate or guard failure {w[:13]}")
        (edge_lo, edge_hi, previous, current, start, end, tail_start, tail_end, order_value,
         beam_lo, beam, beam_hi, first_before, last_before, first_after, last_after) = w[13:29]
        before, after = (dict(zip(DEVICES, w[j:j + len(DEVICES)], strict=True)) for j in (29, 42))
        if (not quiet(before) or not quiet(after)
                or any(before[k] != after[k] for k in ("dp_start", "dp_end", "dp_current"))):
            raise ValueError(f"{key}: nonquiet devices")
        old = (alias_word(3), alias_word(lines * 4 - 1))
        expected = (0x69ac7295,) * 2 if state == "dirty" else old
        if ((first_before, last_before) != old or (first_after, last_after) != expected
                or order_value != ((ORDER_TAG ^ 0x531b) if tail == "ordered" else 0)):
            raise ValueError(f"{key}: alias publication or ordered read")
        opening = [elapsed(start, edge_hi), elapsed(start, edge_lo)]
        stamps = (edge_lo, edge_hi, start, end, tail_start, tail_end, beam_lo, beam_hi)
        timeline = [elapsed(t, edge_lo) for t in stamps]
        if ((previous & 0x3fe, current & 0x3fe) != (382, 384) or opening[0] < age
                or elapsed(end, start) == 0 or timeline != sorted(timeline) or timeline[-1] >= 0x80000000):
            raise ValueError(f"{key}: inconsistent Count/beam apertures")
        rows.append(dict(sequence=seq, visit=visit, scanout=mode, age=age, state=state, origin_offset=origin,
                         shape=shape, tail_kind=tail, lines=lines, stores=768, opening=opening,
                         count=dict(edge=[edge_lo, edge_hi], issue=[start, end], tail=[tail_start, tail_end],
                                    end_beam=[beam_lo, beam_hi]), beam=[previous, current, beam],
                         issue=elapsed(end, start), tail=elapsed(tail_end, tail_start),
                         through_tail=elapsed(tail_end, start), ordered_value=order_value,
                         backing=[list(old), [first_after, last_after]], device=[before, after]))
    return dict(sha256=sha256(raw).hexdigest(), target=target, victim=alias, framebuffer=screen,
                ordered_word=ordered, vi=video, rows=rows)


AXES = {
    "visible-minus-closed": ("scanout", "visible", "closed"),
    "strided-minus-packed": ("shape", "strided", "packed"),
    "origin-8-minus-0": ("origin_offset", 8, 0),
    "dirty-minus-clean": ("state", "dirty", "clean"),
    "clean-minus-warm": ("state", "clean", "warm"),
}
KEYS = ("scanout", "age", "state", "origin_offset", "shape", "tail_kind")


def contrasts(report):
    for name, (key, high, low) in AXES.items():
        fixed = tuple(k for k in KEYS if k != key)
        index = {}
        for row in report["rows"]:
            if row[key] in (high, low):
                values = tuple(row[k] for k in fixed)
                index.setdefault(values, {high: [], low: []})[row[key]].append(row)
        for values, arms in index.items():
            pairs = []
            for a, b in product(arms[high], arms[low]):
                if intersects(a["opening"], b["opening"]):
                    pairs.append(dict(sequences=[a["sequence"], b["sequence"]],
                                      opening=[a["opening"], b["opening"]],
                                      signed={m: a[m] - b[m] for m in METRICS}))
            yield dict(contrast=name, conditions=dict(zip(fixed, values, strict=True)), pairs=pairs)


def reference_errors(report, refs):
    controls = {}
    for ref in refs:
        if any(report[k] != ref[k] for k in ("target", "victim", "framebuffer", "ordered_word")):
            raise ValueError("Reference placement must match the measured packet")
        for row in ref["rows"]:
            controls.setdefault(tuple(row[k] for k in KEYS), []).append(row)
    for row in report["rows"]:
        key = tuple(row[k] for k in KEYS)
        eligible = [r for r in controls[key] if intersects(row["opening"], r["opening"])]
        signed = {}
        for metric in METRICS:
            if eligible:
                observed = [r[metric] for r in eligible]
                signed[metric] = [row[metric] - max(observed), row[metric] - min(observed)]
        yield dict(sequence=row["sequence"], references=len(eligible), signed=signed)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report))
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("Use distinct cold console reference packets")
            report["reference_errors"] = list(reference_errors(report, refs))
    except (OSError, ValueError) as exc:
        p.exit(1, str(exc) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
