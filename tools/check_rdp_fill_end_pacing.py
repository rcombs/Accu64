#!/usr/bin/env python3
"""Decode the #378 FEP1 crossover and preserve signed Count intervals."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s16I")
ROW = struct.Struct(">58I")
MODES = ("stopped", "closed", "visible")
SUBMISSIONS = ("single", "paced")
OBSERVERS = ("current", "cmd_busy", "pipe_busy", "raw_dp")
COLORS = [0xBDE7BDE7] * 5
GUARDS = [0x19A719A7, 0xFF10013F]


def signed(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def delta(after, before):
    return [after[0] - before[1], after[1] - before[0]]


def decode(raw):
    (magic, version, count, complete, failed, stride, start, end, color, scanout, code, write,
     read, step, command_hash, field_lo, field_hi) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"FEP1", 1, 48, ROW.size):
        raise ValueError("Unexpected FEP1 header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected FEP1 packet length")
    field = [field_lo, field_hi]
    rows = []
    for index in range(complete):
        words = list(ROW.unpack_from(raw, HEADER.size + index * stride))
        repeat, mode, paced, observer, flags = words[:5]
        epoch, beam_lo, beam_hi, launch_vi = words[19:23]
        slots = [words[i:i + 2] for i in range(23, 31, 2)]
        edge = words[31:33] if words[32] else None
        stop = words[36:38]
        cause_irq = words[40:42] if words[41] else None
        if paced:
            ends = [start + 80, start + 128, start + 176, end]
        else:
            ends = [end, 0, 0, 0]
        offers = [dict(count=slot, end=value) for slot, value in zip(slots, ends, strict=True) if value]
        phase = [signed(epoch, beam_hi), signed(epoch, beam_lo)]
        if mode == 0:
            phase = delta(phase, field)
        rows.append(dict(
            repeat=repeat, mode=MODES[mode], submission=SUBMISSIONS[paced], observer=OBSERVERS[observer],
            failed=flags, epoch=epoch, beam=[beam_lo, beam_hi], anchor_vi=launch_vi,
            launch_vi=words[38], launch_control=words[39], stop=stop,
            vi=dict(zip(("control", "h_start", "v_start", "origin", "width", "x_scale", "y_scale"),
                        words[5:12], strict=True)),
            devices=dict(zip(("sp", "ai_len", "ai_status", "pi", "si", "ri_before", "ri_after"),
                             words[12:19], strict=True)),
            slots=slots, offers=offers, first_offer_phase=[
                phase[0] + offers[0]["count"][0], phase[1] + offers[0]["count"][1],
            ] if epoch else None,
            edge=edge, edge_left_censored=bool(edge and not edge[0]),
            from_first_end=delta(edge, offers[0]["count"]) if edge else None,
            from_final_end=delta(edge, offers[-1]["count"]) if edge else None,
            edge_prior=words[33], edge_value=words[34], cause=words[35], cause_irq=cause_irq,
            cause_from_first_end=delta(cause_irq, offers[0]["count"]) if cause_irq else None,
            cause_from_final_end=delta(cause_irq, offers[-1]["count"]) if cause_irq else None,
            edge_minus_cause_irq=delta(edge, cause_irq) if edge and cause_irq else None,
            settled=words[42:44],
            terminal=dict(zip(("start", "end", "current", "status", "raw_mi", "after_ack"),
                              words[44:50], strict=True)),
            colors=words[50:55], guards=words[55:57], command_hash=words[57],
        ))
    return dict(magic="FEP1", sha256=sha256(raw).hexdigest(), complete=complete, failed=failed,
                commands=[start, end], color=color, scanout=scanout, command_hash=command_hash,
                layout=dict(code=code, write=write, read=read, step=step),
                field=field, rows=rows, comparisons=compare(rows))


def check(report):
    if report["complete"] != 48 or report["failed"]:
        fails = [(i, row["failed"]) for i, row in enumerate(report["rows"]) if row["failed"]]
        raise ValueError(f"FEP1 incomplete or flagged ({report['complete']}, {report['failed']:#x}) {fails}")
    start, end = report["commands"]
    layout = report["layout"]
    if ([start, end, report["color"], report["scanout"]] != [0x219D80, 0x219E68, 0x1F4580, 0x1CED80]
            or layout["code"] != 0x801AB600 or layout["step"] != 2048
            or not layout["code"] < layout["write"] < layout["read"] < layout["code"] + 0x400
            or not 770000 <= report["field"][0] <= report["field"][1] <= 800000):
        raise ValueError("Unexpected FEP1 layout or measured field")
    keys = [(mode, submission, observer) for mode in MODES for submission in SUBMISSIONS for observer in OBSERVERS]
    schedule = [(0, *key) for key in keys] + [(1, *key) for key in reversed(keys)]
    for i, (row, key) in enumerate(zip(report["rows"], schedule, strict=True)):
        mode = row["mode"]
        vi, devices, terminal = row["vi"], row["devices"], row["terminal"]
        if (row["repeat"], mode, row["submission"], row["observer"]) != key or row["failed"]:
            raise ValueError(f"Unexpected visit {i}")
        if (vi["h_start"] != (0x006C02EC if mode == "visible" else 0)
                or [vi["origin"], vi["width"], vi["v_start"], vi["x_scale"], vi["y_scale"]]
                != [report["scanout"], 320, 0x002501FF, 0x200, 0x400]
                or row["anchor_vi"] & 0x3FE != 192 or signed(row["beam"][1], row["beam"][0]) > 128):
            raise ValueError(f"VI anchor or setup mismatch at visit {i}")
        if mode == "stopped":
            if (row["launch_control"] & 3 or not row["stop"][1]
                    or not 0 <= signed(row["stop"][0], row["beam"][1]) <= 128
                    or not report["field"][1] <= signed(row["epoch"], row["stop"][1]) <= report["field"][1] + 128):
                raise ValueError(f"Stopped field dwell mismatch at visit {i}")
        elif row["launch_vi"] & 0x3FE != 192 or row["launch_control"] != 0x13016 or any(row["stop"]):
            raise ValueError(f"Live launch mismatch at visit {i}")
        if (devices["sp"] & 15 != 1 or devices["ai_len"] or devices["ai_status"] & 0xC0000000
                or (devices["pi"] | devices["si"]) & 3 or not row["cause"] & 0x400
                or row["edge"] is None or row["edge_left_censored"]
                or row["cause_irq"] is None or not 0 < row["cause_irq"][0] < row["cause_irq"][1]
                or terminal["end"] != end or terminal["current"] != end or terminal["status"] & 0x760
                or not terminal["raw_mi"] & 0x20 or terminal["after_ack"] & 0x20
                or row["colors"] != COLORS or row["guards"] != GUARDS
                or row["command_hash"] != report["command_hash"]):
            raise ValueError(f"Device, edge or surface guard mismatch at visit {i}")
        if any(not layout["step"] * i <= lo < hi <= layout["step"] * i + 128
               for i, (lo, hi) in enumerate(row["slots"])):
            raise ValueError(f"END issue aperture mismatch at visit {i}")


def compare(rows):
    cohorts = defaultdict(dict)
    keys = (("mode", "submission"), ("submission", "mode"))
    for axes in keys:
        change, fixed = axes
        for row in rows:
            cohorts[change, row["repeat"], row["observer"], row[fixed]][row[change]] = row
    comparisons = []
    for (axis, repeat, observer, fixed), arms in cohorts.items():
        pairs = (("closed", "stopped"), ("visible", "closed"), ("visible", "stopped")) if axis == "mode" else (
            ("paced", "single"),
        )
        for a, b in pairs:
            if a not in arms or b not in arms or not (arms[a]["edge"] and arms[b]["edge"]):
                continue
            first_phase, second_phase = (arms[name]["first_offer_phase"] for name in (a, b))
            compares = dict(repeat=repeat, observer=observer, fixed=fixed, comparison=f"{a}-minus-{b}",
                            first_offer_apertures=[first_phase, second_phase])
            if first_phase is not None and second_phase is not None:
                compares["phase_overlap"] = max(first_phase[0], second_phase[0]) <= min(first_phase[1], second_phase[1])
            for suffix in ("from_first_end", "from_final_end"):
                compares[suffix] = delta(arms[a][suffix], arms[b][suffix])
            comparisons.append(compares)
    visits = defaultdict(dict)
    for row in rows:
        visits[row["repeat"], row["mode"], row["submission"]][row["observer"]] = row
    for (repeat, mode, submission), arms in visits.items():
        reference = arms.get("raw_dp")
        if reference is None or reference["cause_irq"] is None:
            continue
        for observer in OBSERVERS[:3]:
            measured = arms.get(observer)
            if measured is None or measured["cause_irq"] is None:
                continue
            measured_phase, reference_phase = (row["first_offer_phase"] for row in (measured, reference))
            comparisons.append(dict(
                repeat=repeat, mode=mode, submission=submission, observer=observer,
                comparison="observer-cause-minus-raw-visitor-cause",
                first_offer_apertures=[measured_phase, reference_phase],
                phase_overlap=max(measured_phase[0], reference_phase[0]) <= min(measured_phase[1], reference_phase[1]),
                from_first_end=delta(measured["cause_from_first_end"], reference["cause_from_first_end"]),
                from_final_end=delta(measured["cause_from_final_end"], reference["cause_from_final_end"]),
            ))
    return comparisons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
