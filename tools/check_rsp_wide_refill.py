#!/usr/bin/env python3
"""Decode #1434 WIC1/WIC2/WIC3/WIC4 and compare phase-matched cache and interrupt observations."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from check_rsp_wide_imem import decode_context, delta, subtract
from check_rsp_wide_observer import SAMPLES, signed, visit_key, window

HEADER = struct.Struct(">15I")
TRIAL = struct.Struct(">75I")
MODES = ("quiet", "register", "hit", "clean", "dirty", "hot-store")
STORE_MODES = ("store-hit", "store-clean", "store-dirty")
STORE_TRIAL = struct.Struct(">83I")
CADENCE_TRIAL = struct.Struct(">83I4x3Q")
CLOSE_MAGIC = 0x57494334
TRACE_MASK = 1023
FORMATS = {
    0x57494331: (TRIAL, MODES),
    0x57494332: (STORE_TRIAL, MODES + STORE_MODES),
    0x57494333: (CADENCE_TRIAL, MODES + STORE_MODES),
    CLOSE_MAGIC: (CADENCE_TRIAL, MODES + STORE_MODES),
}
STORE_WITNESSES = ("cached_errors", "published", "backing_first", "backing_last",
                   "cached_first", "cached_last", "settled_first", "settled_last")
EXTRA = ("prime", "dirty_xor", "post_lo", "post_cause", "post_hi", "pre_tag_first", "pre_tag_last")
GUARDS = ("post_tag_first", "post_tag_last", "tag_errors", "backing_errors", "published")


def trace_values(row, packed_words):
    count = row["sample"]["reads"]
    if count > 19 or (count and not row["period"]):
        raise ValueError("Wide IMEM access count exceeds its retained trace")
    packed = (packed_words[0] << 128) | (packed_words[1] << 64) | packed_words[2]
    return [(packed >> (10 * (count - i - 1))) & TRACE_MASK for i in range(count)]


def opening_trace(row, packed_words):
    period, sample = row["period"], row["sample"]
    delays = trace_values(row, packed_words)
    if max(delays, default=0) != min(TRACE_MASK, sample["max_gate_delay"]):
        raise ValueError("WIC3 opening trace disagrees with its maximum delay")

    start = sample["release_lo"]
    rows = []
    previous = None
    for i, late in enumerate(delays):
        scheduled = (i + 1) * period
        saturated = late == TRACE_MASK
        if i in (0, len(delays) - 1):
            exact = delta(sample["first_open" if i == 0 else "last_open"], start) - scheduled
            if min(exact, TRACE_MASK) != late:
                raise ValueError("WIC3 packed opening differs from its raw endpoint")
            late, saturated = exact, False
        offset = scheduled + late
        actual = None if saturated else offset
        rows.append(dict(slot=i + 1, scheduled=scheduled, opening=actual,
                         absolute=None if saturated else (start + offset) & 0xffffffff,
                         late=None if saturated else late, late_at_least=late if saturated else None,
                         gap=actual - previous if actual is not None and previous is not None else None,
                         overran_period=late >= period))
        previous = actual
    return rows


def access_trace(row, packed_words):
    durations = trace_values(row, packed_words)
    maximum = row["sample"]["max_access"]
    if max(durations, default=0) != min(TRACE_MASK, maximum):
        raise ValueError("WIC4 access trace disagrees with its maximum duration")
    if not durations:
        return []
    for index, name in ((0, "first_access"), (-1, "last_access")):
        exact = row[name]
        if min(exact, TRACE_MASK) != durations[index]:
            raise ValueError("WIC4 access trace disagrees with its raw endpoint")
    return [
        dict(slot=i + 1, duration=row["first_access"] if i == 0 else
             row["last_access"] if i == len(durations) - 1 else
             duration if duration < TRACE_MASK else None,
             duration_at_least=TRACE_MASK if 0 < i < len(durations) - 1 and duration == TRACE_MASK else None)
        for i, duration in enumerate(durations)
    ]


def decode(raw):
    magic, stride, total, done, failed, local, length, page, pc, line, code, horizon, demand, alias, log = (
        HEADER.unpack_from(raw))
    if magic not in FORMATS:
        raise ValueError("Invalid WIC1/WIC2/WIC3/WIC4 format")
    trial, modes = FORMATS[magic]
    with_stores = trial != TRIAL
    trace = trial == CADENCE_TRIAL
    periods = (64, 96, 48) if trace else (64, 96)
    arms = 1 + len(periods) * (len(modes) - 1)
    if (stride != trial.size or total != 8 * arms or done > total
            or len(raw) != HEADER.size + total * stride or page & 0x7ff or code & 31 or demand & 15
            or (local, length, line, horizon) != (0x1080, 0xf80, 192, 1280)
            or (alias - demand, log - demand) != (0x2000, 0x800)):
        raise ValueError("Invalid WIC1/WIC2/WIC3/WIC4 header")
    rows = []
    for i in range(done):
        entry = trial.unpack_from(raw, HEADER.size + i * stride)
        mode, period = entry[:2]
        ctx = entry[2:42]
        visit, step = divmod(i, 2 * arms)
        step = 2 * arms - 1 - step if visit & 1 else step
        phase, arm = divmod(step, arms)
        expect_mode = 1 + (arm - 1) % (len(modes) - 1) if arm else 0
        expect_period = periods[(arm - 1) // (len(modes) - 1)] if arm else 0
        if (mode, period, ctx[0], ctx[1], ctx[3], ctx[4]) != (
                expect_mode, expect_period, visit, phase, page + (0x330, 0x380)[phase],
                512 if visit < 2 else 896):
            raise ValueError("Unexpected WIC1/WIC2/WIC3/WIC4 visit order, source or beam gate")
        fields = list(SAMPLES)
        fields[5:7] = ["first_close", "max_access" if with_stores else "max_read"]
        fields[10] = "values_sum"
        sample = dict(zip(fields + list(EXTRA), entry[42:70], strict=True))
        row = decode_context(ctx)
        row.update(observer=modes[mode], period=period, sample=sample,
                   cache=dict(zip(GUARDS, entry[70:75], strict=True)))
        if with_stores:
            row["demand_store"] = dict(zip(STORE_WITNESSES, entry[75:83], strict=True))
        if sample["cause"] & 0x400:
            row["release_to_ip2"] = window(row, "irq_lo", "irq_hi")
        if sample["post_cause"] & 0x400:
            row["post_replay_ip2"] = window(row, "post_lo", "post_hi")
        if sample["reads"]:
            row["first_opening"] = window(row, "first_open", "first_open")
            row["last_opening"] = window(row, "last_open", "last_open")
            suffix = "access" if with_stores else "read"
            row[f"first_{suffix}"] = delta(sample["first_close"], sample["first_open"])
            row[f"last_{suffix}"] = delta(sample["last_close"], sample["last_open"])
            row[f"max_{suffix}"] = sample[f"max_{suffix}"]
        if magic == CLOSE_MAGIC:
            row["access_trace"] = access_trace(row, entry[83:])
        elif trace:
            row["opening_trace"] = opening_trace(row, entry[83:])
        rows.append(row)
    return dict(sha256=hashlib.sha256(raw).hexdigest(), count=done, failed=failed, local=local, length=length,
                page=page, terminal_pc=pc, halfline=line, code=code, window=horizon,
                demand=demand, alias=alias, log=log, rows=rows)


def compare(a, b):
    result = signed(a, b)
    if result["release_overlap"]:
        if a["sample"]["reads"] and b["sample"]["reads"]:
            kind_a = "access" if "demand_store" in a else "read"
            kind_b = "access" if "demand_store" in b else "read"
            for name in ("first", "last", "max"):
                result[f"{name}_{kind_a}"] = a[f"{name}_{kind_a}"] - b[f"{name}_{kind_b}"]
            for name in ("first_opening", "last_opening"):
                result[name] = subtract(a[name], b[name])
        if "post_replay_ip2" in a and "post_replay_ip2" in b:
            result["post_replay_ip2"] = subtract(a["post_replay_ip2"], b["post_replay_ip2"])
        result["published"] = a["cache"]["published"] - b["cache"]["published"]
        if "demand_store" in a:
            result["demand_published"] = a["demand_store"]["published"] - b.get("demand_store", {}).get("published", 0)
    return result


def contrasts(result, references):
    rows = {visit_key(row): row for row in result["rows"]}
    controls = {"register": ("quiet",), "hit": ("register",), "clean": ("hit",), "dirty": ("clean",),
                "hot-store": ("hit",), "store-hit": ("hit",), "store-clean": ("clean", "store-hit"),
                "store-dirty": ("dirty", "store-clean")}
    paired, interactions, cadence = [], [], []
    for (visit, phase, mode, period), a in rows.items():
        for control in controls.get(mode, ()):
            b = rows.get((visit, phase, control, 0 if control == "quiet" else period))
            if b:
                paired.append(dict(visit=visit, phase=phase, observer=mode, period=period, control=control,
                                   **compare(a, b)))
        if period == 48:
            for control_period in (64, 96):
                b = rows.get((visit, phase, mode, control_period))
                if b:
                    cadence.append(dict(visit=visit, phase=phase, observer=mode, period=period,
                                        control_period=control_period, **compare(a, b)))
        if mode == "store-dirty":
            cohort = [rows.get((visit, phase, member, period)) for member in
                      ("store-dirty", "store-clean", "dirty", "clean")]
            if not all(cohort):
                continue
            lo = max(row["release_age"][0] for row in cohort)
            hi = min(row["release_age"][1] for row in cohort)
            same_line = len({row["release_line"] & 0x3fe for row in cohort}) == 1
            item = dict(visit=visit, phase=phase, period=period, release_overlap=(same_line and lo <= hi))
            if item["release_overlap"] and all("release_to_ip2" in row for row in cohort):
                sw_dirty, sw_clean, lw_dirty, lw_clean = [row["release_to_ip2"] for row in cohort]
                item["release_to_ip2"] = subtract(subtract(sw_dirty, sw_clean), subtract(lw_dirty, lw_clean))
                a_work, b_work, c_work, d_work = [row["final"]["work"] for row in cohort]
                item["work"] = (a_work - b_work) - (c_work - d_work)
            interactions.append(item)
    by_reference = []
    for ref in references:
        residuals = []
        for b in ref["rows"]:
            visit, phase, mode, period = visit_key(b)
            a = rows.get((visit, phase, mode, period))
            if a:
                residuals.append(dict(visit=visit, phase=phase, observer=mode, period=period, **compare(a, b)))
        by_reference.append(dict(sha256=ref["sha256"], residuals=residuals))
    out = dict(paired=paired, capture_minus_reference=by_reference)
    if interactions:
        out["store_dirty_interaction"] = interactions
    if cadence:
        out["cadence_comparison"] = cadence
    return out


def pair_traces(closes, openings):
    """Estimate the between-access interval from independently replayed traces."""
    rows = {visit_key(row): row for row in openings["rows"]}
    visits = []
    for close in closes["rows"]:
        if "access_trace" not in close or not close["period"]:
            continue
        visit, phase, observer, period = visit_key(close)
        start = rows.get((visit, phase, observer, period))
        if start is None or "opening_trace" not in start:
            continue
        comparison = compare(close, start)
        closes_seq, opens_seq = close["access_trace"], start["opening_trace"]
        slots = []
        if comparison["release_overlap"] and len(closes_seq) == len(opens_seq):
            for i, current in enumerate(closes_seq[:-1]):
                duration, gap = current["duration"], opens_seq[i + 1]["gap"]
                estimate = gap - duration if duration is not None and gap is not None else None
                slots.append(dict(slot=i + 1, duration=duration, gap=gap, successor_estimate=estimate))
        visits.append(dict(visit=visit, phase=phase, observer=observer, period=period,
                           close_count=len(closes_seq), opening_count=len(opens_seq),
                           slots=slots, **comparison))
    return dict(sha256=openings["sha256"], visits=visits)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--openings", type=Path, action="append", default=[],
                        help="Pair WIC4 durations with independently captured WIC3 openings")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    result = decode(raw)
    total = HEADER.unpack_from(raw)[2]
    result["comparisons"] = contrasts(result, [decode(path.read_bytes()) for path in args.reference])
    if args.openings:
        if HEADER.unpack_from(raw)[0] != CLOSE_MAGIC:
            parser.error("--openings requires a WIC4 packet")
        peers = []
        for path in args.openings:
            opening = path.read_bytes()
            if HEADER.unpack_from(opening)[0] != 0x57494333:
                parser.error("--openings requires WIC3 references")
            peers.append(pair_traces(result, decode(opening)))
        result["opening_references"] = peers
    print(json.dumps(result, indent=2))
    return int(args.check and bool(result["failed"] or result["count"] != total))


if __name__ == "__main__":
    raise SystemExit(main())
