#!/usr/bin/env python3
"""Decode cold-boot VI, Joybus and optional external field observations."""

import argparse
import json
import math
from pathlib import Path
import statistics
import struct

MAGIC = 0x42504831
MOD = 1 << 32
FIELDS = 4352
POLL_FIELDS = (0, 3, 4, 5, 6, 7, 64, 256, 1024, 2048, 4096, 4336)
VI = ("control", "origin", "width", "intr", "current", "burst", "v_sync", "h_sync",
      "leap", "h_start", "v_start", "v_burst", "x_scale", "y_scale")
OBSERVATIONS = ("before_enable", "after_enable", "first_step_before", "first_step_after",
                "first_wrap_before", "first_wrap_after", "first_raw_before", "first_raw_after")
FIXED_WORDS = 8 + 24 + 3 * len(VI) + 4 * len(OBSERVATIONS) + 2 + 4 * 8 + 2
SIZE = (FIXED_WORDS + 25 * len(POLL_FIELDS) + FIELDS) * 4


def diff(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} boot phase bytes, got {len(raw)}")
    words = iter(struct.unpack(f">{SIZE // 4}I", raw))

    def take(n):
        return [next(words) for _ in range(n)]

    magic, version, ready, failure, tv, fields, transactions, irq_line = take(8)
    if (magic, version, ready) != (MAGIC, 1, 1):
        raise ValueError("Invalid boot phase packet header")
    origin = next(words)

    def stamp(t):
        return (t - origin) % MOD

    def bounds():
        return [stamp(t) for t in take(2)]

    def entry(lo, hi):
        names = ("current", "control", "intr", "v_sync", "h_sync", "burst", "leap",
                 "mi", "cp0_status", "loader")
        return dict(count=[stamp(lo), stamp(hi)], raw_count=[lo, hi],
                    **dict(zip(names, take(len(names)), strict=True)))

    def beam():
        lo, current, mi, hi = take(4)
        return dict(count=[stamp(lo), stamp(hi)], current=current, mi=mi)

    elf = entry(origin, next(words))
    main = entry(*take(2))
    writes = {name: dict(count=bounds(), value=next(words)) for name in VI}
    points = {name: beam() for name in OBSERVATIONS}
    delivery = bounds()
    handled = [beam() for _ in range(8)]
    tail_wrap = bounds()
    joybus = []
    for _ in POLL_FIELDS:
        cmd, field, done, response = take(4)
        before, after = beam(), beam()
        wr_issue, wr_irq, rd_issue, rd_irq = (bounds() for _ in range(4))
        wr_status, rd_status, wr_ack, rd_ack, rx = take(5)
        joybus.append(dict(command=cmd, field=field, done=done, reply=response, rx=rx,
                           before=before, after=after, wr_issue=wr_issue, wr_irq=wr_irq,
                           rd_issue=rd_issue, rd_irq=rd_irq, wr_status=wr_status,
                           rd_status=rd_status, wr_ack=wr_ack, rd_ack=rd_ack))
    service = [stamp(t) for t in take(FIELDS)]
    return dict(failure=failure, tv=tv, fields=fields, transactions=transactions, irq_line=irq_line,
                elf=elf, main=main, writes=writes, points=points, delivery_enable=delivery,
                handled=handled, tail_wrap=tail_wrap, joybus=joybus, service=service)


def check(data):
    errors = []
    if (data["failure"], data["tv"], data["fields"], data["transactions"], data["irq_line"]) != (
            0, 1, FIELDS, len(POLL_FIELDS), 8):
        return [f"Guest setup or completion: {data['failure']:#x}, "
                f"{data['fields']} IRQs, {data['transactions']} Joybus exchanges"]
    control = data["writes"]["control"]["count"]
    points = data["points"]
    first_raw = points["first_raw_after"]
    if (not data["elf"]["count"][1] or data["elf"]["loader"] != data["main"]["loader"] or not data["elf"]["count"][1] <= data["main"]["count"][0]
            <= data["main"]["count"][1] <= control[0] <= control[1]
            or data["writes"]["control"]["value"] != 0x13016
            or data["writes"]["v_sync"]["value"] != 525
            or data["writes"]["h_sync"]["value"] != 3093
            or data["writes"]["leap"]["value"] != 0x0c150c15):
        errors.append("ELF, main or programmed VI order")
    if (points["first_raw_before"]["mi"] & 8 or not first_raw["mi"] & 8
            or not control[0] <= first_raw["count"][1] <= data["delivery_enable"][0]
            <= data["handled"][0]["count"][0]
            or (points["first_wrap_before"]["current"] & 0x3fe) < 516
            or (points["first_wrap_after"]["current"] & 0x3fe) > 4):
        errors.append("Raw MI.VI, CPU service or first field wrap")
    service = data["service"]
    if (any(a >= b for a, b in zip(service, service[1:]))
            or [r["count"][0] for r in data["handled"]] != service[:8]
            or not service[-1] <= data["tail_wrap"][0] <= data["tail_wrap"][1]):
        errors.append("VI service continuity or tail wrap")
    earlier = control[1]
    for i, (row, field) in enumerate(zip(data["joybus"], POLL_FIELDS, strict=True)):
        start = service[field - 1] if field else points["first_wrap_after"]["count"][1]
        if (row["done"] != 2 or row["command"] != (1 if i else 0xff) or row["field"] != field
                or row["rx"] != (4 if i else 3) or row["wr_ack"] & 2 or row["rd_ack"] & 2
                or row["wr_status"] & 0x1003 != 0x1000 or row["rd_status"] & 0x1003 != 0x1000
                or (i and row["reply"] != 0) or (not i and row["reply"] >> 16 != 0x0500)
                or not max(start, earlier) <= row["before"]["count"][0]
                    <= row["wr_issue"][0] <= row["wr_issue"][1] <= row["wr_irq"][1] <= row["rd_issue"][0]
                    <= row["rd_issue"][1] <= row["rd_irq"][1] <= row["after"]["count"][1]):
            errors.append(f"Joybus reply, transaction or order at index {i}")
        earlier = row["after"]["count"][1]
    return errors


def extent(values):
    return [min(values), max(values)]


def field_rate(stamps):
    # Compare 256-field spans after the startup window. Retain the whole series.
    spans = [(stamps[i + 256] - stamps[i]) / 256
             for i in range(64, len(stamps) - 256, 256)]
    if not spans:
        raise ValueError("Insufficient late field observations")
    return dict(median=statistics.median(spans), spans=spans, range=extent(spans))


def guest_summary(data):
    control = data["writes"]["control"]["count"]
    points = data["points"]

    def edge(name):
        return [points[f"first_{name}_before"]["count"][0],
                points[f"first_{name}_after"]["count"][1]]

    phase = dict(control_from_elf=control, control_from_main=diff(control, data["main"]["count"]),
                 first_step=diff(edge("step"), control), first_wrap=diff(edge("wrap"), control),
                 first_raw_vi=diff(edge("raw"), control),
                 first_vi_callback=diff(data["handled"][0]["count"], control),
                 raw_vi_to_first_callback=diff(data["handled"][0]["count"], edge("raw")),
                 first_reset_issue=diff(data["joybus"][0]["wr_issue"], control),
                 first_read_issue=diff(data["joybus"][1]["wr_issue"], control))
    stamps = data["service"]
    rate = field_rate(stamps)
    tail = diff(data["tail_wrap"], edge("wrap"))
    return dict(phase_count=phase, cpu_count_per_field=rate, first_to_tail_wrap_count=tail,
                callback_step_count=extent([b - a for a, b in zip(stamps, stamps[1:])]))


def board_trace(path):
    lines = [line.rsplit("\t", 1)[-1] for line in Path(path).read_text().splitlines()]
    start, = [i for i, line in enumerate(lines) if line.startswith("BF:S ")]
    ecount, jcount, overflow, arm, power_lo, power_hi, off_us, on_us = map(
        int, lines[start].split()[1:])
    captured = lines[start + 1:start + 1 + ecount + jcount]
    if len(captured) != ecount + jcount or lines[start + 1 + len(captured):][:1] != ["BF:END"]:
        raise ValueError("Missing end of board timestamp dump")
    edges, joybus = [], []
    last = 0
    for i, line in enumerate(captured):
        kind, *fields = line.split()
        if i < ecount and kind == "BF:E" and len(fields) == 3:
            tick, field, cost = map(int, fields)
            time = last + (tick - last) % MOD
            edges.append(dict(tick=tick, unfolded_tick=time, field=field, service_cost_ticks=cost))
            last = time
        elif i >= ecount and kind == "BF:J" and len(fields) == 5:
            begin, end, field, port, command = map(int, fields)
            joybus.append(dict(begin=begin, end=end, field=field, port=port, command=command))
        else:
            raise ValueError(f"Invalid board timestamp row {line}")
    read_log = [line for line in lines if line.startswith("F:")]
    return dict(power_tick=[power_lo, power_hi], arm_tick=arm, off_microseconds=(on_us - off_us) % MOD,
                overflow=overflow, edges=edges, joybus=joybus, read_log=read_log)


def board_summary(data, guest, board, hz):
    power = board["power_tick"]
    edges = [e for e in board["edges"] if e["unfolded_tick"] >= power[0]]
    results = dict(edges=len(edges), overflow=board["overflow"], off_microseconds=board["off_microseconds"])
    wire_rows = [line.split() for line in board["read_log"]]
    if len(wire_rows) == len(POLL_FIELDS) - 1 and all(
            r[0] == "F:1" and r[3:7] == ["0"] * 4 and r[7:] == ["256", "0", "jb4-neutral.m64"]
            for r in wire_rows):
        first_read, last_read = wire_rows[0], wire_rows[-1]
        results["legacy_p1_read_window"] = dict(
            first=[float(first_read[1]), int(first_read[2])], last=[float(last_read[1]), int(last_read[2])],
            detected_fields=int(last_read[2]) - int(first_read[2]),
            elapsed_seconds=float(last_read[1]) - float(first_read[1]))
    if not edges:
        return results
    stamps = [e["unfolded_tick"] for e in edges]
    if len(stamps) < 321:
        results["registration"] = "Insufficient field records; raw stamps retained"
        return results
    rate = field_rate(stamps)
    period = rate["median"]
    gaps = [b - a for a, b in zip(stamps, stamps[1:])]
    # These rows remain observations, even when the inferred edge count differs from the guest.
    abnormal = [i for i, gap in enumerate(gaps) if not .95 * period <= gap <= 1.05 * period]
    outlier_indices = set(abnormal)
    clean = [i not in outlier_indices for i in range(len(gaps))]
    # Separate the first capture from the beginning of sustained field cadence.
    # Requiring eight following intervals keeps isolated startup GPIO events visible.
    first_steady = next((i for i in range(len(clean) - 7) if all(clean[i:i + 8])), None)
    results.update(
        board_ticks_per_field=rate, board_microseconds_per_field=period * 1e6 / hz,
        first_gpio_service_from_power_us=[(stamps[0] - t) * 1e6 / hz for t in reversed(power)],
        edge_handler_work_ticks=extent([e["service_cost_ticks"] for e in edges]),
        spacing_outliers=[dict(first=i, second=i + 1, ticks=gaps[i]) for i in abnormal],
        late_spacing_us=extent([t * 1e6 / hz for t in gaps[64:]]))
    if first_steady is not None:
        results.update(steady_start_index=first_steady, steady_edges=len(edges) - first_steady,
                       steady_from_power_us=[(stamps[first_steady] - t) * 1e6 / hz for t in reversed(power)],
                       nonperiodic_prefix_from_power_us=[
                           [(tick - t) * 1e6 / hz for t in reversed(power)] for tick in stamps[:first_steady]])
    joybus = board["joybus"]
    expected = list(zip([1] * len(POLL_FIELDS), (0xff,) + (1,) * (len(POLL_FIELDS) - 1)))
    if [(j["port"], j["command"]) for j in joybus] != expected:
        results["registration"] = "Joybus sequence differs; raw stamps retained"
        return results
    cpu_rate = guest["cpu_count_per_field"]
    ratio = cpu_rate["median"] / period
    ratio_range = [cpu_rate["range"][0] / rate["range"][1], cpu_rate["range"][1] / rate["range"][0]]
    timing = data["joybus"]
    first = power[0] + (joybus[0]["begin"] - power[0]) % MOD
    starts, ends, intercepts = [], [], []
    for j, row in zip(joybus, timing, strict=True):
        # Unwrap DWT with the coarse elapsed Joybus schedule. Subsequent calculations
        # use the captured tick, never the predicted tick.
        predict = first + (row["wr_issue"][0] - timing[0]["wr_issue"][0]) / ratio
        begin = j["begin"] + round((predict - j["begin"]) / MOD) * MOD
        end = begin + (j["end"] - j["begin"]) % MOD
        starts.append(begin)
        ends.append(end)
        intercepts.append([row["wr_issue"][0] - begin * ratio, row["rd_irq"][1] - end * ratio])
    intercept = [max(p[0] for p in intercepts), min(p[1] for p in intercepts)]
    results.update(cpu_count_per_board_tick=ratio, observed_rate_ratio_range=ratio_range,
                   joybus_gpio_windows_ticks=list(zip(starts, ends)),
                   joybus_dispatch_width_us=extent([(b - a) * 1e6 / hz for a, b in zip(starts, ends)]),
                   clock_intercept_count=intercept,
                   per_transaction_intercept_count=intercepts)
    # Use the actual Joybus brackets to bound the first GPIO timestamp directly.
    # This includes the measured late ratio spread and avoids precision from a point fit.
    landmarks = {"first_gpio": stamps[0]}
    if first_steady is not None:
        landmarks["steady_gpio"] = stamps[first_steady]
    for name, stamp in landmarks.items():
        limits = []
        for row, begin, end in zip(timing, starts, ends, strict=True):
            lo = min((stamp - begin) * r for r in ratio_range)
            hi = max((stamp - end) * r for r in ratio_range)
            limits.append([row["wr_issue"][0] + lo, row["rd_irq"][1] + hi])
        bounds = [max(p[0] for p in limits), min(p[1] for p in limits)]
        results[f"per_transaction_{name}_count"] = limits
        if bounds[0] <= bounds[1]:
            results[f"{name}_from_vi_enable_count"] = diff(bounds, data["writes"]["control"]["count"])
    segments = []
    for i, k in ((0, 1), (1, 5), (5, 8), (1, len(timing) - 1)):
        gained = sum(ends[i] < t <= ends[k] for t in stamps)
        elapsed = ends[k] - ends[i]
        periods = elapsed / period
        # Use the measured late-period spread as well as an arbitrary starting phase.
        low, high = rate["range"]
        segments.append(dict(polls=[i, k], detections=gained, steady_phase_range=[
            math.floor(elapsed / high), math.ceil(elapsed / low)], elapsed_periods=periods,
            board_counter_delta=(joybus[k]["field"] - joybus[i]["field"] if i else None),
            guest_callbacks_at_poll=[timing[i]["field"], timing[k]["field"]]))
    results["detections_vs_steady_phase"] = segments
    # GPIO ISR service follows the most recent serviced Joybus callback when
    # the shared IRQ could have delayed a pending edge. No electrical time is inferred.
    results["edges_within_five_us_of_joybus"] = [
        i for i, t in enumerate(stamps) if any(0 <= t - end <= hz * 5e-6 for end in ends)]
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--board-log", type=Path)
    parser.add_argument("--board-hz", type=int, default=600_000_000)
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    errors = check(data)
    out = dict(errors=errors)
    if not errors:
        out["guest"] = guest_summary(data)
    if args.board_log:
        board = board_trace(args.board_log)
        if not errors:
            out["external"] = board_summary(data, out["guest"], board, args.board_hz)
        if not args.summary:
            out["board_trace"] = board
    if not args.summary:
        out["guest_trace"] = data
    print(json.dumps(out, indent=2))
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
