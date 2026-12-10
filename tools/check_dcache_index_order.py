#!/usr/bin/env python3
"""Verify explicit indexed writeback placement and ordered CPU read timing."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">25I")
TRIAL = struct.Struct(">36I")
VISITS = 2
VIDEO = ("off", "blank", "visible")
PHASES = ((192, 256), (192, 768), (416, 1216))
LAYOUTS = ("leading", "trailing", "spaced", "split")
POPULATIONS = (1, 2, 16)
ORDERS = ("sync", "backing", "distinct")
CASES = tuple(product(LAYOUTS, POPULATIONS, ORDERS))
ARM_COUNT = VISITS * len(VIDEO) * len(PHASES) * len(CASES) * 2
SIZE = HEADER.size + ARM_COUNT * TRIAL.size
ROW_ORDERS = ("sync", "backing", "same_row", "same_bank", "other_bank")
ROW_CASES = tuple(("trailing", 1, order) for order in ROW_ORDERS)
ROW_PHASES = ((192, 1280), (192, 1216), (192, 256))
AGES = (0, 64, 1024)
ROW_ARMS = VISITS * len(VIDEO) * len(ROW_PHASES) * len(ROW_CASES) * 2
ROW_SIZE = HEADER.size + ROW_ARMS * TRIAL.size
PHASE_VISITS = 8
PHASE_VIDEO = ("blank", "visible")
PHASE_CELLS = tuple(product(LAYOUTS[:2], (2, 16), ORDERS, range(2), (False, True)))
PHASE_DELAY = 768
PHASE_ARMS = PHASE_VISITS * len(PHASE_VIDEO) * len(PHASE_CELLS)
PHASE_ROW = struct.Struct(">41I")
PHASE_SIZE = HEADER.size + PHASE_ARMS * PHASE_ROW.size
BAD_ORDER_TIMING = 32

TRACE = ("edge_lo", "edge_hi", "previous_line", "current_line", "issue_start",
         "issue_end", "order_start", "order_end", "final_sync", "value",
         "pre_cache_errors", "pre_back_errors", "writeback_errors", "invalid_errors")
DEVICES = ("sp", "dp", "ai_len", "ai_status", "pi", "si", "control", "horizontal")
METRICS = ("issue", "dispatch", "order", "final_sync", "through_order")
HEADER_VI = {0: 0x13016, 2: 320, 3: 1023, 6: 525, 7: 3093, 8: 0x0c150c15,
             9: 0, 10: 0x002501ff, 12: 512, 13: 1024}


def elapsed(end, begin):
    return ((end - begin + 0x80000000) & 0xffffffff) - 0x80000000


def trial(words):
    trace = dict(zip(TRACE, words[:14], strict=True))
    before = dict(zip(DEVICES, words[14:22], strict=True))
    after = dict(zip(DEVICES, words[22:30], strict=True))
    row = dict(zip(("sequence", "failed", "dirty", "guard_errors", "address", "expected"),
                   words[30:36], strict=True))
    alignment = [elapsed(trace["issue_start"], trace[k]) for k in ("edge_hi", "edge_lo")]
    periods = intervals(lambda end, begin: elapsed(trace[end], trace[begin]))
    return dict(**row, trace=trace, before=before, after=after, alignment=alignment, timing=periods)


def intervals(span):
    return dict(issue=span("issue_end", "issue_start"), dispatch=span("order_start", "issue_end"),
                order=span("order_end", "order_start"), final_sync=span("final_sync", "order_end"),
                through_order=span("order_end", "issue_start"))


def decode_phase(raw):
    h = HEADER.unpack_from(raw)
    if (h[:3], h[6:9]) != ((0x44494f31, 3, 1), (PHASE_ROW.size, 0x1e0000, 0x3e0000)):
        raise ValueError("Invalid fixed-placement phase header")
    rows = []
    axes = product(range(PHASE_VISITS), PHASE_VIDEO, PHASE_CELLS)
    for (visit, video, (layout, count, order, shift, dirty)), words in zip(
            axes, PHASE_ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        row = trial(words)
        t = row["trace"]
        edge, start, previous, returned, synced = words[36:]
        before_order = 1 - elapsed(t["order_start"], previous)
        halves = dict(edge_hi=elapsed(edge, t["edge_hi"]), issue_start=elapsed(start, t["issue_start"]),
                      issue_end=1 - before_order, order_start=before_order,
                      order_end=elapsed(returned, t["order_end"]), final_sync=elapsed(synced, t["final_sync"]))

        def clocks(end, begin):
            return 2 * elapsed(t[end], t[begin]) + halves[end] - halves[begin]

        def bracket(stamp):
            return [clocks(stamp, "edge_hi"), 2 * elapsed(t[stamp], t["edge_lo"]) + halves[stamp]]

        witnessed = all(half in (0, 1) for half in halves.values()) and elapsed(previous, t["issue_end"]) == 1
        row.update(visit=visit, video=video, layout=layout, count=count, order=order,
                   shift=shift, treatment=dirty,
                   adjacent=dict(edge_next=edge, issue_next=start, order_previous=previous,
                                 order_next=returned, sync_next=synced), halves=halves,
                   cpu_clocks=intervals(clocks) if witnessed else None,
                   issue_clock_age=bracket("issue_start") if witnessed else None,
                   order_clock_age=bracket("order_start") if witnessed else None)
        rows.append(row)
    return dict(version=3, failed=h[3], tv=h[4], complete=h[5], low=h[7], high=h[8], distinct=h[9],
                screen=h[10], vi=list(h[11:]), rows=rows)


def decode(raw):
    if len(raw) == PHASE_SIZE:
        return decode_phase(raw)
    if len(raw) not in (SIZE, ROW_SIZE):
        raise ValueError(f"Invalid CACHE 0x01 placement report size {len(raw)}")
    h = HEADER.unpack_from(raw)
    locality = len(raw) == ROW_SIZE
    version = 2 if locality else 1
    address_pairs = ((0x180000, 0x080000), (0x1e0000, 0x0e0000)) if locality else (
        (0x180000, 0x380000), (0x1e0000, 0x3e0000))
    cases = ROW_CASES if locality else CASES
    if (h[:3], h[6]) != ((0x44494f31, version, 1), TRIAL.size) or h[7:9] not in address_pairs:
        raise ValueError("Invalid CACHE 0x01 placement report header")
    rows = []
    axes = product(range(VISITS), VIDEO, range(len(PHASES)), cases, (False, True))
    for ((visit, video, phase, (layout, count, order), dirty), words) in zip(
            axes, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        row = trial(words)
        trace = row["trace"]
        row.update(visit=visit, video=video, phase=phase, layout=layout, count=count, order=order,
                   treatment=dirty)
        if locality:
            row["requested_dwell"] = AGES[phase]
            row["order_alignment"] = [elapsed(trace["order_start"], trace[k]) for k in ("edge_hi", "edge_lo")]
        rows.append(row)
    return dict(version=version, failed=h[3], tv=h[4], complete=h[5], low=h[7], high=h[8], distinct=h[9],
                screen=h[10], vi=list(h[11:]), rows=rows)


def quiet(d, video):
    return (d["sp"] & 0xd == 1 and not d["dp"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3
            and d["control"] == (0 if video == "off" else 0x13016)
            and d["horizontal"] == (0x006c02ec if video == "visible" else 0))


def check(data):
    if data["version"] == 3:
        return check_phase(data)
    locality = data["version"] == 2
    arm_count, cases, phases = (ROW_ARMS, ROW_CASES, ROW_PHASES) if locality else (ARM_COUNT, CASES, PHASES)
    if (data["failed"], data["tv"], data["complete"]) != (0, 1, arm_count):
        return [f"Incomplete capture (state {data['failed']}, {data['complete']}/{arm_count} arms)"]
    errors = []
    if any(data["vi"][i] != v for i, v in HEADER_VI.items()) or data["vi"][1] != data["screen"]:
        errors.append("Programmed NTSC geometry differs")
    if data["distinct"] != data["high"] + 8192 + 16:
        errors.append("Distinct read aliases a swept line or crosses the expected bank")
    for r in data["rows"]:
        visit, video, phase, layout, n, order, dirty = (
            r[k] for k in ("visit", "video", "phase", "layout", "count", "order", "treatment"))
        label = f"{visit + 1} {video} phase {phase + 1} {layout} {n} {order} dirty={dirty}"
        video_slot = VIDEO.index(video)
        cell = cases.index((layout, n, order))
        if visit & 1:
            cell, video_slot = len(cases) - 1 - cell, len(VIDEO) - 1 - video_slot
        expected_sequence = 1 + (((visit * len(VIDEO) + video_slot) * len(phases) + phase) *
                                 len(cases) + cell) * 2 + (dirty ^ (visit & 1))
        if r["sequence"] != expected_sequence or r["dirty"] != (n if dirty else 0):
            errors.append(f"{label}: trial order or dirty population")
        trace = r["trace"]
        target_line, delay = phases[phase]
        beam = [trace[k] for k in ("previous_line", "current_line")]
        if ((video == "off" and beam != [0xffffffff, 0xffffffff])
                or (video != "off" and [value & 0x3fe for value in beam] != [target_line - 2, target_line])
                or not delay <= r["alignment"][0] <= r["alignment"][1] <= delay + 256
                or any(value < 0 for value in r["timing"].values())
                or (locality and not AGES[phase] <= r["timing"]["dispatch"] <= AGES[phase] + 32)):
            errors.append(f"{label}: phase or Count ordering")
        if not quiet(r["before"], video) or not quiet(r["after"], video):
            errors.append(f"{label}: idle devices or aperture")
        if (r["failed"] or r["guard_errors"] or any(trace[k] for k in TRACE[-4:])):
            errors.append(f"{label}: cached state, writeback, invalidation or guards")
        last = 511 if layout == "trailing" else ((n - 1) * (512 // n) if layout == "spaced" else n - 1)
        bank = data["high"] if layout == "split" and last & 1 else data["low"]
        if order == "backing":
            expected = (0x79b24000 if dirty else 0x3268c000) ^ last
            address = 0xa0000000 | (bank + 16 * last)
        elif locality and order in ROW_ORDERS[2:]:
            index = 383 if order == "same_bank" else last
            alternate = order == "other_bank"
            expected = 0x1c38e502 ^ (alternate << 28) ^ (index << 5) ^ 2
            address = 0xa0000000 | ((data["high"] if alternate else data["low"]) + index * 16 + 8)
        elif order == "distinct":
            expected, address = 0xa6b19d47, 0xa0000000 | data["distinct"]
        else:
            expected, address = 0, 0
        if (r["expected"], trace["value"], r["address"]) != (expected, expected, address):
            errors.append(f"{label}: first ordered observation")
    return errors


def differences(a, b):
    return {metric: a[metric] - b[metric] for metric in METRICS}


def check_phase(data):
    errors = []
    if (data["failed"], data["tv"], data["complete"]) != (0, 1, PHASE_ARMS):
        errors.append(f"Guest status {data['failed']:#x}, {data['complete']}/{PHASE_ARMS} visits")
    if any(data["vi"][i] != v for i, v in HEADER_VI.items()) or data["vi"][1] != data["screen"]:
        errors.append("Programmed NTSC geometry differs")
    if data["distinct"] != data["high"] + 8192 + 16:
        errors.append("Incorrect distinct address")
    for r in data["rows"]:
        if not r["sequence"]:
            continue
        t = r["trace"]
        cell = tuple(r[k] for k in ("layout", "count", "order", "shift", "treatment"))
        visit, video, slot = r["visit"], PHASE_VIDEO.index(r["video"]), PHASE_CELLS.index(cell)
        if visit & 1:
            video, slot = len(PHASE_VIDEO) - 1 - video, len(PHASE_CELLS) - 1 - slot
        expected_sequence = 1 + (visit * len(PHASE_VIDEO) + video) * len(PHASE_CELLS) + slot
        if r["sequence"] != expected_sequence or r["dirty"] != (r["count"] if r["treatment"] else 0):
            errors.append(f"Visit {r['sequence']}: arm order or population")
        if r["failed"] or r["guard_errors"] or any(t[k] for k in TRACE[-4:]):
            errors.append(f"Visit {r['sequence']}: guest arm status {r['failed']:#x}")
        if not quiet(r["before"], r["video"]) or not quiet(r["after"], r["video"]):
            errors.append(f"Visit {r['sequence']}: idle device or VI control")
        last = 511 if r["layout"] == "trailing" else r["count"] - 1
        if r["order"] == "backing":
            expected = (0x79b24000 if r["treatment"] else 0x3268c000) ^ last
            address = 0xa0000000 | (data["low"] + 16 * last)
        elif r["order"] == "distinct":
            expected, address = 0xa6b19d47, 0xa0000000 | data["distinct"]
        else:
            expected, address = 0, 0
        if (t["value"], r["expected"], r["address"]) != (expected, expected, address):
            errors.append(f"Visit {r['sequence']}: ordered data")
        if r["cpu_clocks"] is None or r["issue_clock_age"][0] != 2 * PHASE_DELAY + r["shift"]:
            errors.append(f"Visit {r['sequence']}: launch or half-clock witness")
    return errors


def overlap(a, b, shift=0):
    return max(a[0] + shift, b[0]) <= min(a[1] + shift, b[1])


def has_phase_witness(row):
    return (row["sequence"] and row["cpu_clocks"] is not None
            and not row["failed"] & ~BAD_ORDER_TIMING)


def phase_pairs(data):
    keys = ("visit", "video", "layout", "count", "order")
    groups = {}
    for r in data["rows"]:
        if has_phase_witness(r):
            group = groups.setdefault(tuple(r[k] for k in keys), {})
            group[r["shift"], r["treatment"]] = r
    out = []
    for key, arms in groups.items():
        if len(arms) != 4:
            continue
        p = dict(zip(keys, key, strict=True))
        for dirty in (False, True):
            early, late = arms[0, dirty], arms[1, dirty]
            a, b = early["order_clock_age"], late["order_clock_age"]
            p["dirty" if dirty else "clean"] = dict(
                sequence=[early["sequence"], late["sequence"]],
                issue_age=[early["issue_clock_age"], late["issue_clock_age"]],
                one_clock_issue=(late["issue_clock_age"][0] - early["issue_clock_age"][0] == 1
                                 and overlap(early["issue_clock_age"], late["issue_clock_age"], 1)),
                order_age=[a, b], order_age_step=b[0] - a[0],
                one_clock_order=(b[0] - a[0] == 1 and overlap(a, b, 1)),
                count_change=differences(late["timing"], early["timing"]),
                clock_change=differences(late["cpu_clocks"], early["cpu_clocks"]))
        for scale, field in (("count_deltas", "timing"), ("clock_deltas", "cpu_clocks")):
            early = differences(arms[0, True][field], arms[0, False][field])
            late = differences(arms[1, True][field], arms[1, False][field])
            p[scale] = dict(early_dirty_minus_clean=early, late_dirty_minus_clean=late,
                            late_minus_early=differences(late, early))
        out.append(p)
    return out


def phase_reference(data, physical):
    keys = ("video", "layout", "count", "order", "shift", "treatment")
    controls = {}
    for boot in physical:
        if boot["version"] != 3 or check_phase(boot):
            raise ValueError("Reference must be a qualified fixed-placement phase packet")
        for r in boot["rows"]:
            controls.setdefault(tuple(r[k] for k in keys), []).append(r)
    comparisons = []
    for r in data["rows"]:
        if not has_phase_witness(r):
            continue
        key = tuple(r[k] for k in keys)
        for p in controls[key]:
            if (r["issue_clock_age"][0] == p["issue_clock_age"][0] and
                    overlap(r["issue_clock_age"], p["issue_clock_age"])):
                comparisons.append(dict(**dict(zip(keys, key, strict=True)), visit=r["visit"],
                                        reference_visit=p["visit"], ordered_age_overlap=overlap(
                                            r["order_clock_age"], p["order_clock_age"]),
                                        signed_count=differences(r["timing"], p["timing"]),
                                        signed_clocks=differences(r["cpu_clocks"], p["cpu_clocks"])))
    return comparisons


def paired(data):
    rows = iter(data["rows"])
    pairs = []
    for clean, dirty in zip(rows, rows, strict=True):
        delta = differences(dirty["timing"], clean["timing"])
        pair = dict(**{k: dirty[k] for k in ("visit", "video", "phase", "layout", "count", "order")},
                    dirty_minus_clean=delta)
        if data["version"] == 2:
            order_phase = {key: row["order_alignment"] for key, row in
                           (("clean", clean), ("dirty", dirty))}
            clean_phase, dirty_phase = order_phase.values()
            pair.update(requested_dwell=dirty["requested_dwell"], order_phase=order_phase,
                        clean_dirty_phase_overlap=max(clean_phase[0], dirty_phase[0])
                        <= min(clean_phase[1], dirty_phase[1]),
                        through_order_minus_issue=delta["through_order"] - delta["issue"])
        pairs.append(pair)
    return pairs


def comparisons(pairs):
    def cross(axis, control):
        keys = tuple(k for k in ("visit", "video", "phase", "layout", "count", "order") if k != axis)
        get = {(tuple(p[k] for k in keys), p[axis]): p["dirty_minus_clean"] for p in pairs}
        return [dict(**{k: p[k] for k in (*keys, axis)}, minus=control,
                     contrast=differences(p["dirty_minus_clean"],
                                          get[(tuple(p[k] for k in keys), control)]))
                for p in pairs if p[axis] != control]
    if pairs and "requested_dwell" in pairs[0]:
        return dict(dwell=cross("phase", 0), aperture=cross("video", "blank"),
                    tail=cross("order", "sync"),
                    locality=[p for p in cross("order", "same_row") if p["order"] in ROW_ORDERS[3:]])
    return dict(placement=cross("layout", "leading"), aperture=cross("video", "blank"),
                phase=cross("phase", 0), tail=cross("order", "sync"),
                read_target=[p for p in cross("order", "distinct") if p["order"] == "backing"])


def paired_envelopes(boots):
    bounds = {}
    for boot in boots:
        if errors := check(boot):
            raise ValueError(f"Invalid physical reference: {errors[:4]}")
        for p in paired(boot):
            key = (p["video"], p["phase"], p["layout"], p["count"], p["order"])
            by_metric = bounds.setdefault(key, {k: [] for k in METRICS})
            for metric, value in p["dirty_minus_clean"].items():
                by_metric[metric].append(value)
    return {key: {k: [min(v), max(v)] for k, v in values.items()} for key, values in bounds.items()}


def against_reference(pairs, bounds):
    result = []
    for p in pairs:
        key = (p["video"], p["phase"], p["layout"], p["count"], p["order"])
        observed = p["dirty_minus_clean"]
        expected = bounds[key]
        signed = {m: [observed[m] - expected[m][1], observed[m] - expected[m][0]] for m in METRICS}
        result.append(dict(**{k: p[k] for k in ("visit", "video", "phase", "layout", "count", "order")},
                           reference=expected, signed=signed,
                           outside=[m for m, b in signed.items() if not b[0] <= 0 <= b[1]]))
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", action="append", type=Path, default=[])
    cli.add_argument("--report-only", action="store_true")
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    errors = check(data)
    if data["version"] == 3:
        refs = [decode(path.read_bytes()) for path in args.reference]
        print(json.dumps(dict(**data, pairs=phase_pairs(data),
                              reference=phase_reference(data, refs) if refs else None, errors=errors), indent=2))
        return bool(errors and not args.report_only)
    pairs = paired(data)
    if args.reference:
        physical = [decode(path.read_bytes()) for path in args.reference]
        if any(p["version"] != data["version"] for p in physical):
            cli.error("References must match the CACHE placement variant")
        ref = against_reference(pairs, paired_envelopes(physical))
    else:
        ref = None
    print(json.dumps(dict(**data, pairs=pairs, comparisons=comparisons(pairs),
                         reference=ref, errors=errors), indent=2))
    return bool(not args.report_only and (errors or (ref and any(p["outside"] for p in ref))))


if __name__ == "__main__":
    raise SystemExit(main())
