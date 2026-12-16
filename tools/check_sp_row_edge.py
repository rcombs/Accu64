#!/usr/bin/env python3
"""Decode RWE1, SLT1, LTE1 and LBP1 RSP timing visits."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_row_width import CLOCK_FIELDS, EXTRA, ROW_FIELDS
from scope_mailbox import decode as decode_mailbox

FIELDS = (
    "magic version completed errors count stride per_visit code live source toggle local scalar_local "
    "scalar_stride scalar_delay sp_start sp_offer sp_poll sp_break scalar_break line command scan "
    "scan_hash hsync leap vsync"
).split()
EXTENSION = (
    "cut release_age visible first_status line188_previous line188_current line188_lo line188_hi "
    "line190_previous line190_current line190_lo line190_hi ri_before_lo ri_before_hi ri_after_lo ri_after_hi"
).split()
HEADER = Struct(f">{len(FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS + CLOCK_FIELDS + EXTRA + EXTENSION) + 64}I")
TAP_ROW = Struct(f">{len(ROW_FIELDS + CLOCK_FIELDS + EXTRA + EXTENSION)}I")
WIDTHS = (32, 200, 272)
AGES = (768, 1152, 1536)
PREFIX = ((60, 40, 39), (50, 33, 32), (39, 26, 25))
CUTS = ("full", "prefix-before", "prefix-after", "offer-before", "offer-after")
SCALAR = ((128, 1), (200, 1), (200, 0))
POLL_ARMS = len(WIDTHS) * len(AGES) * len(CUTS)
ARMS = POLL_ARMS + len(SCALAR)
PER_VISIT = 2 * ARMS
LOCAL_WIDTHS = (32, 128, 200)
LOCAL_GAPS = (4, 20, 192)
LOCAL_OPS = ("nop", "busy", "dmem")
LOCAL_TAPS = len(LOCAL_GAPS) * len(LOCAL_OPS)
LOCAL_PER_WIDTH = 2 * LOCAL_TAPS + 2
LOCAL_REPEATS = 2
LOCAL_PER_VISIT = len(LOCAL_WIDTHS) * LOCAL_PER_WIDTH * LOCAL_REPEATS
NO_TOUCH = 6
FIRST_TAP = 7
EDGE_WIDTHS = (32, 200)
EDGE_GAPS = (4, 12, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 26, 28, 32, 36, 40, 44, 48, 52, 192)
EDGE_DRY_GAPS = (4, 16, 20, 24, 32, 52, 192)
EDGE_ALU_ONLY = (16, 19, 21, 24, 40)
EDGE_CONTROLS = (4, 20, 32, 52, 192)
EDGE_DRY_CONTROLS = (4, 20, 192)


def edge_arms():
    for active, gaps in ((1, EDGE_GAPS), (0, EDGE_DRY_GAPS)):
        controls = EDGE_CONTROLS if active else EDGE_DRY_CONTROLS
        for gap in gaps:
            if gap in controls:
                yield active, gap, "nop"
                yield active, gap, "alu"
            elif active and gap in EDGE_ALU_ONLY:
                yield active, gap, "alu"
            yield active, gap, "busy"
            yield active, gap, "dmem"


EDGE_ARMS = tuple(edge_arms())
EDGE_PER_VISIT = len(EDGE_WIDTHS) * len(EDGE_ARMS) * LOCAL_REPEATS


BEAT_WIDTHS = (128, 136, 200, 272)


def beat_arms():
    for profile, width in enumerate(BEAT_WIDTHS):
        if width in (128, 136):
            nops, gaps, busy = (31,), (*range(31, 38), 41), ()
        elif width == 200:
            nops, gaps, busy = (28, 45), range(28, 46), (35, 36, 39, 40)
        else:
            nops = (29, 57)
            gaps = (16, 29, 30, 33, 34, 35, 36, 39, 40, 43, 44, 47, 48, 53, 54, 56, 57)
            busy = ()
        for gap in gaps:
            if gap in nops:
                yield profile, 1, gap, "nop"
            if gap in busy:
                yield profile, 1, gap, "busy"
            yield profile, 1, gap, "dmem"
        if width == 200:
            for gap, op in ((35, "nop"), (35, "busy"), (35, "dmem"), (36, "busy"), (36, "dmem")):
                yield profile, 0, gap, op


BEAT_ARMS = tuple(beat_arms())
BEAT_PER_VISIT = len(BEAT_ARMS) * LOCAL_REPEATS


def expected_beat(index):
    visit, arm = divmod(index, BEAT_PER_VISIT)
    if visit:
        arm = BEAT_PER_VISIT - 1 - arm
    mode = arm // LOCAL_REPEATS
    profile, direction, _, _ = BEAT_ARMS[mode]
    return visit, arm, 0, profile, FIRST_TAP + mode, 1152, BEAT_WIDTHS[profile], direction, 64


def expected(index):
    visit, arm = divmod(index, PER_VISIT)
    if visit:
        arm = PER_VISIT - 1 - arm
    visible, mode = divmod(arm, ARMS)
    if mode >= POLL_ARMS:
        profile = mode - POLL_ARMS
        width, direction = SCALAR[profile]
        return visit, arm, visible, profile, 5, 1152, width, direction, 64
    age, sub = divmod(mode, len(CUTS) * len(WIDTHS))
    profile, cut = divmod(sub, len(CUTS))
    n = (64, PREFIX[age][profile] - 2, PREFIX[age][profile] + 2, 0, 1)[cut]
    return visit, arm, visible, profile, cut, AGES[age], WIDTHS[profile], 1 + (profile == 2), n


def expected_local(index):
    visit, arm = divmod(index, LOCAL_PER_VISIT)
    if visit:
        arm = LOCAL_PER_VISIT - 1 - arm
    profile, mode = divmod(arm // LOCAL_REPEATS, LOCAL_PER_WIDTH)
    if mode < 2 * LOCAL_TAPS:
        cut = FIRST_TAP + mode % LOCAL_TAPS
        direction = int(mode < LOCAL_TAPS)
    else:
        cut = 0 if mode == 2 * LOCAL_TAPS else NO_TOUCH
        direction = 1
    return visit, arm, 0, profile, cut, 1152, LOCAL_WIDTHS[profile], direction, 64


def expected_edge(index):
    visit, arm = divmod(index, EDGE_PER_VISIT)
    if visit:
        arm = EDGE_PER_VISIT - 1 - arm
    profile, mode = divmod(arm // LOCAL_REPEATS, len(EDGE_ARMS))
    direction, _, _ = EDGE_ARMS[mode]
    return visit, arm, 0, profile, FIRST_TAP + mode, 1152, EDGE_WIDTHS[profile], direction, 64


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short SP row-edge header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    late = h["magic"] == 0x4c425031
    dense = late or h["magic"] == 0x4c544531
    local = h["magic"] == 0x534c5431 or dense
    if late:
        magic, parameter, name, per_visit, row_format, plan = (
            0x4c425031, 66, "LBP1", BEAT_PER_VISIT, TAP_ROW, expected_beat)
    elif dense:
        magic, parameter, name, per_visit, row_format, plan = (
            0x4c544531, 62, "LTE1", EDGE_PER_VISIT, TAP_ROW, expected_edge)
    elif local:
        magic, parameter, name, per_visit, row_format, plan = (
            0x534c5431, 59, "SLT1", LOCAL_PER_VISIT, ROW, expected_local)
    else:
        magic, parameter, name, per_visit, row_format, plan = (
            0x52574531, 56, "RWE1", PER_VISIT, ROW, expected)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (
            1510, parameter, 0, name):
        raise ValueError(f"expected the #1510 {name} mailbox")
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"]) != (
            magic, 1, 2 * per_visit, row_format.size, per_visit):
        raise ValueError(f"unexpected {name} format")
    if h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * row_format.size:
        raise ValueError(f"invalid {name} packet length")

    rows = []
    common_length = len(ROW_FIELDS + CLOCK_FIELDS + EXTRA)
    for index, values in enumerate(row_format.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        clock_end = len(ROW_FIELDS + CLOCK_FIELDS)
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):clock_end], strict=True))
        r.update(zip(EXTRA, values[clock_end:common_length], strict=True))
        r.update(zip(EXTENSION, values[-len(EXTENSION):], strict=True))
        r["polls"] = [] if dense else list(values[common_length:common_length + 64])
        fields = "visit arm visible profile cut release_age width direction repetitions".split()
        if tuple(r[key] for key in fields) != plan(index):
            raise ValueError(f"wrong {name} reciprocal order at row {index + 1}")
        r["clock"] = s
        cut = r["cut"]
        if local:
            r["repeat"] = r["arm"] % LOCAL_REPEATS
        if dense:
            if late:
                _, _, gap, r["observer"] = BEAT_ARMS[cut - FIRST_TAP]
                r["destination_stride"] = 512 if r["width"] > h["scalar_stride"] else h["scalar_stride"]
            else:
                _, gap, r["observer"] = EDGE_ARMS[cut - FIRST_TAP]
            r["tap_slot"] = gap
            r["tap_pc"] = h["sp_offer"] + 4 * (gap + 1)
        elif cut >= FIRST_TAP:
            gap, operation = divmod(cut - FIRST_TAP, len(LOCAL_OPS))
            r["observer"] = LOCAL_OPS[operation]
            r["tap_slot"] = LOCAL_GAPS[gap]
        else:
            r["observer"] = (*CUTS, "scalar", "scalar-after-poll")[cut]
        r["addresses"] = [h["source"] ^ (h["toggle"] if i % 2 else 0) for i in range(r["descriptors"])]
        if s["stage"] == 3:
            describe_timing(r)
        rows.append(r)
    comparisons = compare_edges(rows) if dense else compare_local(rows) if local else compare(rows)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), comparisons=comparisons)


def describe_timing(r):
    s = r["clock"]
    r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
    r["interrupt"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["edge_lo"], s["edge_hi"])
    r["elapsed"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
    r["line_periods"] = [
        interval(r["line190_lo"], r["line190_hi"], r["line188_lo"], r["line188_hi"]),
        interval(s["edge_lo"], s["edge_hi"], r["line190_lo"], r["line190_hi"]),
    ]
    # Estimate one more period from both measured intervals. Widen to include
    # each interval independently and any variation between the two.
    r["line194_estimate"] = [min(x[0] for x in r["line_periods"]), max(x[1] for x in r["line_periods"])]
    r["interrupt_from_estimated_line194"] = delta(r["interrupt"], r["line194_estimate"])
    if r["cut"] <= 2 or r["cut"] == NO_TOUCH:
        poll_total = sum(r["polls"])
        peak = max(r["polls"])
        r["total_polls_including_clear"] = poll_total
        r["longest_poll_run"] = peak
        r["longest_ordinals"] = [i for i, n in enumerate(r["polls"]) if n == peak]
        r["long_polls"] = [[i, n] for i, n in enumerate(r["polls"]) if n >= 10]
        r["elapsed_minus_4_5_total_polls_x2"] = [2 * x - 9 * poll_total for x in r["elapsed"]]


def compare(rows):
    polled = {}
    scalar = {}
    full_trains = {}
    comparisons = []
    for r in rows:
        if r["errors"] or "elapsed" not in r:
            continue
        key = (r["visit"], r["visible"], r["release_age"])
        if r["cut"] == 5:
            scalar.setdefault(key, {})[r["profile"]] = r
        else:
            polled.setdefault((*key, r["width"]), {})[r["cut"]] = r
            if r["cut"] == 0:
                full_trains[(*key, r["width"])] = r

    for (visit, visible, age, width), cuts in polled.items():
        if set(cuts) != set(range(len(CUTS))):
            continue
        full, shorter, longer, before, after = (cuts[i] for i in range(len(CUTS)))
        release = shared(*(r["release"] for r in cuts.values()))
        offer_proxy = [before["interrupt"][0], after["interrupt"][1]]
        item = dict(visit=visit, visible=visible, release_age=age, width=width,
                    release_overlap=release,
                    same_opening_ri=len({r["ri_before"] for r in cuts.values()}) == 1,
                    first_offer_proxy_from_line192=offer_proxy,
                    first_offer_proxy_from_release=[
                        before["elapsed"][0], after["elapsed"][1]],
                    prefixes=[dict(repetitions=p["repetitions"],
                                   polls_match_full=p["polls"][:p["repetitions"]] == full["polls"][:p["repetitions"]],
                                   interrupt_from_estimated_line194=p["interrupt_from_estimated_line194"])
                              for p in (shorter, longer)])
        if release is not None:
            # Estimate timing within the full train using its poll-free
            # average, including the small final footer. The prefix replays
            # are independent Count measurements of the same progression.
            r = full
            start = sum(offer_proxy) / 2
            end = sum(r["interrupt"]) / 2
            edge = sum(r["line194_estimate"]) / 2
            per_descriptor = (end - start - 4.5 * r["total_polls_including_clear"]) / r["repetitions"]
            estimate = start - edge
            longest = []
            for i, n in enumerate(r["polls"]):
                finish = estimate + per_descriptor + 4.5 * n
                if i in r["longest_ordinals"]:
                    longest.append(dict(ordinal=i, polls=n, estimated_span_from_line194=[estimate, finish]))
                estimate = finish
            item["longest_poll_estimates"] = longest
        comparisons.append(item)

    for (visit, visible, age), runs in scalar.items():
        if set(runs) != set(range(len(SCALAR))):
            continue
        comparisons.append(dict(visit=visit, visible=visible, release_age=age,
                                scalar_release_overlap=shared(*(r["release"] for r in runs.values())),
                                same_opening_ri=len({r["ri_before"] for r in runs.values()}) == 1,
                                scalar_read200_minus_read128=delta(runs[1]["elapsed"], runs[0]["elapsed"]),
                                scalar_read128_minus_inert=delta(runs[0]["elapsed"], runs[2]["elapsed"]),
                                scalar_read200_minus_inert=delta(runs[1]["elapsed"], runs[2]["elapsed"])))

    for (visit, visible, age, width), run in full_trains.items():
        if visible and (control := full_trains.get((visit, 0, age, width))):
            comparisons.append(dict(visit=visit, release_age=age, width=width,
                                    vertical_release_overlap=shared(run["release"], control["release"]),
                                    same_opening_ri=run["ri_before"] == control["ri_before"],
                                    passing_minus_closed_polls=run["longest_poll_run"] - control["longest_poll_run"],
                                    passing_minus_closed_elapsed=delta(run["elapsed"], control["elapsed"])))
        if width == 200 and (control := full_trains.get((visit, visible, age, 32))):
            comparisons.append(dict(
                visit=visit, visible=visible, release_age=age,
                width_release_overlap=shared(run["release"], control["release"]),
                same_opening_ri=run["ri_before"] == control["ri_before"],
                read200_minus_read32_residual_x2=delta(run["elapsed_minus_4_5_total_polls_x2"],
                                                     control["elapsed_minus_4_5_total_polls_x2"])))
    return comparisons


def compare_local(rows):
    taps, polled = {}, {}
    for r in rows:
        if r["errors"] or "elapsed" not in r:
            continue
        key = (r["visit"], r["width"], r["ri_before"])
        if "tap_slot" in r:
            group = taps.setdefault((*key, r["tap_slot"]), {})
            group.setdefault((r["direction"], r["observer"]), []).append(r)
        else:
            group = polled.setdefault(key, {})
            group.setdefault(r["cut"], []).append(r)

    comparisons = []
    for (visit, width, ri, gap), group in taps.items():
        keys = tuple((state, operation) for state in (0, 1) for operation in LOCAL_OPS)
        if set(group) != set(keys):
            continue
        for index, samples in enumerate(zip(*(group[key] for key in keys))):
            idle_nop, idle_busy, idle_dmem, live_nop, live_busy, live_dmem = samples
            common = dict(visit=visit, width=width, ri=ri, pair=index, tap_slot=gap)
            for operation, idle, live in (("busy", idle_busy, live_busy), ("dmem", idle_dmem, live_dmem)):
                idle_cost = delta(idle["elapsed"], idle_nop["elapsed"])
                live_cost = delta(live["elapsed"], live_nop["elapsed"])
                comparisons.append(dict(common, observer=operation, live_minus_nop=live_cost,
                                        inert_minus_nop=idle_cost,
                                        live_minus_inert_operand_cost=delta(live_cost, idle_cost),
                                        arms=[r["arm"] for r in (live, live_nop, idle, idle_nop)],
                                        release_overlap=shared(*(r["release"] for r in (live, live_nop, idle, idle_nop)))))
            comparisons.append(dict(common, observer="busy-minus-dmem",
                                    live_elapsed=delta(live_busy["elapsed"], live_dmem["elapsed"]),
                                    inert_elapsed=delta(idle_busy["elapsed"], idle_dmem["elapsed"]),
                                    arms=[r["arm"] for r in (live_busy, live_dmem, idle_busy, idle_dmem)],
                                    release_overlap=shared(*(r["release"] for r in (live_busy, live_dmem, idle_busy, idle_dmem)))))
    for (visit, width, ri), group in polled.items():
        if set(group) != {0, NO_TOUCH}:
            continue
        for index, (original, scalar) in enumerate(zip(group[0], group[NO_TOUCH])):
            comparisons.append(dict(visit=visit, width=width, ri=ri, pair=index, observer="scalar-after-poll",
                                    scalar_minus_dmem_elapsed=delta(scalar["elapsed"], original["elapsed"]),
                                    scalar_minus_dmem_polls=scalar["total_polls_including_clear"]
                                    - original["total_polls_including_clear"],
                                    scalar_minus_dmem_residual_x2=delta(scalar["elapsed_minus_4_5_total_polls_x2"],
                                                                       original["elapsed_minus_4_5_total_polls_x2"]),
                                    arms=[scalar["arm"], original["arm"]],
                                    release_overlap=shared(scalar["release"], original["release"])))
    return comparisons


def compare_edges(rows):
    cohorts = {}
    for row in rows:
        if not row["errors"] and "elapsed" in row:
            key = (row["visit"], row["width"], row["ri_before"])
            cohorts.setdefault(key, []).append(row)

    def peer(row, options):
        return min(options, key=lambda other: (
            shared(row["release"], other["release"]) is None,
            abs(row["tap_slot"] - other["tap_slot"]), abs(row["arm"] - other["arm"]),
        ), default=None)

    comparisons = []
    for (visit, width, ri), group in cohorts.items():
        by_op = {}
        for row in group:
            by_op.setdefault((row["direction"], row["observer"]), []).append(row)
        for row in group:
            direction, op, gap = row["direction"], row["observer"], row["tap_slot"]
            if op == "nop":
                continue
            control = peer(row, by_op.get((direction, "nop"), ()))
            if control is None:
                continue
            cost = delta(row["elapsed"], control["elapsed"])
            item = dict(visit=visit, width=width, ri=ri, tap_slot=gap, observer=op,
                        direction=direction, arms=[row["arm"], control["arm"]],
                        nop_slot=control["tap_slot"], observed_elapsed=row["elapsed"],
                        nop_elapsed=control["elapsed"], minus_nop=cost,
                        release_overlap=shared(row["release"], control["release"]))
            if direction:
                dry = peer(row, [r for r in by_op.get((0, op), ()) if r["tap_slot"] == gap])
                dry_nop = peer(dry, by_op.get((0, "nop"), ())) if dry else None
                if dry_nop:
                    dry_cost = delta(dry["elapsed"], dry_nop["elapsed"])
                    item.update(inert_minus_nop=dry_cost, inert_arms=[dry["arm"], dry_nop["arm"]],
                                live_minus_inert_operand_cost=delta(cost, dry_cost),
                                joint_release_overlap=shared(row["release"], control["release"],
                                                             dry["release"], dry_nop["release"]))
                if op == "busy":
                    local = peer(row, [r for r in by_op.get((1, "dmem"), ()) if r["tap_slot"] == gap])
                    if local:
                        item.update(busy_minus_dmem=delta(row["elapsed"], local["elapsed"]),
                                    dmem_arm=local["arm"],
                                    busy_dmem_release_overlap=shared(row["release"], local["release"]))
            comparisons.append(item)
    return comparisons


def check(report):
    late = report["magic"] == 0x4c425031
    dense = late or report["magic"] == 0x4c544531
    local_scope = report["magic"] == 0x534c5431 or dense
    name = "LBP1" if late else "LTE1" if dense else "SLT1" if local_scope else "RWE1"
    failed = [(r["arm"], r["visit"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
    if report["errors"] or failed or report["completed"] != report["count"]:
        raise ValueError(f"{name} completed {report['completed']}/{report['count']}, flags "
                         f"{report['errors']:#x}, rows {failed}")
    fields = "source toggle local scalar_local scalar_stride scalar_delay sp_start sp_offer sp_poll sp_break line hsync leap vsync".split()
    if tuple(report[key] for key in fields) != (
            0x460040, 1024, 0x400, 0x800, 256, 288 if local_scope else 96, 0x500, 0x530, 0x544,
            0x594, 192, 3093, 0x0c150c15, 525):
        raise ValueError(f"{name} placement or video clock differs")
    if local_scope and report["scalar_break"] != 0x9d8:
        raise ValueError(f"{name} resident worker layout differs")
    for r in report["rows"]:
        cut, reps, n = r["cut"], r["repetitions"], r["descriptors"]
        polled = cut <= 2 or cut == NO_TOUCH
        scalar = cut == 5 or cut >= FIRST_TAP
        marker = cut in (3, 4)
        stride = r.get("destination_stride", report["scalar_stride"])
        slots = (4096 - report["scalar_local"]) // stride
        local = report["scalar_local"] + ((reps - 1) % slots) * stride if scalar else report["local"]
        pc = (report["scalar_break"] if scalar else report["sp_offer"] + 4 * (cut == 4)
              if marker else report["sp_break"])
        if (r["setup"] != 3 or r["clock"]["stage"] != 3 or not r["clock"]["iterations"] or
                r["groups"] != (0 if marker else reps) or r["bad_payload"] or
                r["sp_status"] & 15 != 3 or r["sp_pc"] != pc + 4 or
                r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or
                r["ri_before"] & r["ri_after"] & 0x20000 == 0 or
                r["vi_h"] or r["vi_v"] != (0x002501ff if r["visible"] else 0x03ff0000) or
                r["vi_width"] != 320 or r["vi_control"] != 0x13016 or r["vi_origin"] != report["scan"] or
                {r["dpc_start"], r["dpc_end"], r["dpc_current"]} != {report["command"]} or
                not all(r["polls"][:reps if polled else 0]) or any(r["polls"][reps if polled else 0:]) or
                n != (reps if r["direction"] else 0) or r["bytes"] != n * r["width"] or
                (n and (r["sp_dram"] != r["addresses"][-1] + r["width"] or
                        r["sp_mem"] != (local + r["width"]) & 0xff8 or
                        (r["sp_rd"], r["sp_wr"]) != (0xff8, 0xff8)))):
            raise ValueError(f"{name} functional guard at visit {r['visit']} arm {r['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--allow-partial", action="store_true", help="retain a failed guest's raw observations")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if not args.allow_partial:
            check(report)
    except ValueError as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
