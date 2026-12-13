#!/usr/bin/env python3
"""Decode the #1509 per-load VI service scope."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">16I")
ROW = Struct(">59I")
COUNTS = (17, 2, 2, 2, 3)
KEYS = tuple(product(*(range(n) for n in COUNTS)))
BODIES = ("single", "paced", "registers")
VIDEO = "control origin width v_sync h_sync leap h_start v_start x_scale y_scale refresh beam".split()
HALFLINES = (384, 400)


def elapsed(a, b):
    return (a - b) & 0xffffffff


def intersection(*intervals):
    lo = max(x[0] for x in intervals)
    hi = min(x[1] for x in intervals)
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size or raw[:4] not in (b"ZVB1", b"ZVB2"):
        raise ValueError("Not a VI service packet")
    standard = raw[:4] == b"ZVB2"
    (magic, version, stride, total, complete, flags, target, near, far, code, load_pc,
     halfline, first_age, step, period, saved_mask) = HEADER.unpack_from(raw)
    if ((version, stride, total, target, near, far, code, halfline, first_age, step, period) !=
            (2 if standard else 1, ROW.size, 2 * len(KEYS), 0x1a2000, 0x1a4400, 0x4a4400, 0x801a2800, 384, 1568, 8, 48) or
            len(raw) != HEADER.size + total * stride or complete > total or not code <= load_pc < code + 0x800):
        raise ValueError("Unexpected VI service layout")
    rows = []
    for offset, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(offset, len(KEYS))
        phase, origin, gate, axis, body = KEYS[arm]
        line = HALFLINES[axis] if standard else halfline
        scale = 0x200 if standard else (0x100, 0x1c0)[axis]
        sequence, errors = values[:2]
        expected_sequence = offset + 1 if not visit else total - arm
        if not sequence:
            continue
        if sequence != expected_sequence:
            raise ValueError(f"Unexpected VI service sequence at row {offset}")
        (prime_start, prime_close, prime_lo, prime_hi, type_off, type_on,
         arm_beam, mi_before, mi_asserted, mi_acked, beam_lo, beam, beam_hi) = values[2:15]
        video = [dict(zip(VIDEO, values[i:i + 12], strict=True)) for i in (15, 27)]
        age, edge_lo, edge_hi, pointer = values[39:43]
        cuts = []
        for i in range(1 if body == 0 else 8):
            issue, close = values[43 + 2 * i:45 + 2 * i]
            planned = age + i * period
            cuts.append(dict(issue=issue, close=close, planned=planned,
                             issue_age=[elapsed(issue, edge_hi), elapsed(issue, edge_lo)],
                             return_age=[elapsed(close, edge_hi), elapsed(close, edge_lo)],
                             slip=elapsed(issue, edge_hi) - planned, latency=elapsed(close, issue)))
        expected_age = first_age + phase * step
        if not errors and (age != expected_age or pointer != target | 0xa0000000):
            raise ValueError(f"Unexpected issue age or pointer at row {offset}")
        if standard and not errors and ((arm_beam & 0x3fe, beam & 0x3fe) != (line - 4, line) or
                mi_before & 8 or not mi_asserted & 8 or mi_acked & 8 or
                not 1568 <= elapsed(prime_start, prime_hi) <= 1584 or
                any(v["x_scale"] != scale or v["origin"] != (near, far)[origin] or
                    v["h_start"] != (0x006c02ec if gate else 0) for v in video)):
            raise ValueError(f"Unexpected VI service line, prime or video state at row {offset}")
        rows.append(dict(visit=visit, phase=phase, origin=(near, far)[origin], visible=bool(gate),
                         scale=scale, halfline=line, body=BODIES[body], sequence=sequence, flags=errors,
                         prime=[prime_start, prime_close], prime_edge=[prime_lo, prime_hi],
                         dwell=[elapsed(cuts[0]["issue"], prime_close), elapsed(cuts[0]["issue"], prime_start)],
                         type_disable=[type_off, type_on], arm_beam=arm_beam,
                         mi=[mi_before, mi_asserted, mi_acked], beam_read=[beam_lo, beam, beam_hi], video=video,
                         edge=[edge_lo, edge_hi], pointer=pointer, cuts=cuts))
    return dict(magic=raw[:4].decode(), sha256=sha256(raw).hexdigest(), total=total,
                complete=complete, flags=flags, target=target,
                origins=[near, far], load_pc=load_pc, code=code, halfline=halfline, period=period,
                halflines=list(HALFLINES) if standard else [halfline],
                saved_mask=saved_mask, rows=rows)


def indexed(report):
    axis = "halfline" if report.get("magic") == "ZVB2" else "scale"
    fields = ("visit", "phase", "origin", "visible", axis, "body")
    return {tuple(row[k] for k in fields): row for row in report["rows"] if not row["flags"]}


def comparisons(report):
    standard = report.get("magic") == "ZVB2"
    modes = HALFLINES if standard else (0x100, 0x1c0)
    rows = indexed(report)
    pairs, quartets = [], []
    for (visit, phase, origin, visible, axis_value, body), a in rows.items():
        key = (visit, phase, origin, visible, axis_value, body)
        controls = []
        if not visible:
            controls.append(("visible_minus_closed", (visit, phase, origin, True, axis_value, body)))
        if origin == report["origins"][0]:
            controls.append(("remote_minus_near", (visit, phase, report["origins"][1], visible, axis_value, body)))
        if body == "single":
            controls.append(("paced_first_minus_single", (visit, phase, origin, visible, axis_value, "paced")))
        if body == "registers":
            controls.append(("paced_minus_registers", (visit, phase, origin, visible, axis_value, "paced")))
        if standard and axis_value == modes[0]:
            controls.append(("line_400_minus_384", (visit, phase, origin, visible, modes[1], body)))
        for axis, other in controls:
            b = rows.get(other)
            if b is None:
                continue
            slot_pairs = [dict(issue_overlap=intersection(x["issue_age"], y["issue_age"]),
                               return_overlap=intersection(x["return_age"], y["return_age"]),
                               delta=y["latency"] - x["latency"]) for x, y in zip(a["cuts"], b["cuts"])]
            pairs.append(dict(key=key, other=other, axis=axis, cuts=slot_pairs,
                              dwell_overlap=intersection(a["dwell"], b["dwell"])))
        if visible or axis_value != modes[0]:
            continue
        cohort = [rows.get((visit, phase, origin, v, x, body))
                  for v, x in product((False, True), modes)]
        if any(item is None for item in cohort):
            continue
        cuts = []
        for c0, c1, v0, v1 in zip(*(r["cuts"] for r in cohort), strict=True):
            closed = c1["latency"] - c0["latency"]
            opened = v1["latency"] - v0["latency"]
            cuts.append(dict(issue_overlap=intersection(*(c["issue_age"] for c in (c0, c1, v0, v1))),
                             closed=closed, visible=opened, interaction=opened - closed))
        quartets.append(dict(visit=visit, phase=phase, origin=origin, body=body,
                             dwell_overlap=intersection(*(r["dwell"] for r in cohort)), cuts=cuts,
                             latency_sum_interaction=sum(c["interaction"] for c in cuts)))
    return {"pairs": pairs, ("line_gate" if standard else "scale_gate"): quartets}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the ROM timing and functional guards")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["compared"] = comparisons(report)
    print(json.dumps(report, indent=2))
    return int(args.check and (report["flags"] != 0 or report["complete"] != report["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
