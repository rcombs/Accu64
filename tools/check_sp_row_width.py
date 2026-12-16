#!/usr/bin/env python3
"""Decode SP row widths, page orders, CPU refill prefixes and handoff phases."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_sustained_rsp import CLOCK_FIELDS
from check_rdp_triangle_pipeline import delta, interval, shared
from check_rsp_descriptor_contention import ROW_FIELDS
from scope_mailbox import decode as decode_mailbox

FIELDS = """
magic version completed errors count stride source step max_bytes local code live
sp_start sp_issue sp_poll sp_break beam end_age release_age scan scan_hash command
cpu_first cpu_hot cpu_alias cpu_sink issue_to_poll poll_period phases repetitions
profiles singles
""".split()
EXTRA = "arm width direction phase repetitions local_hash".split()
PROFILES = ((0, 320), *((1, n) for n in (32, 64, 72, 80, 128, 136, 200, 216, 232, 256, 320)),
            *((2, n) for n in (32, 80, 272, 544)))
SINGLES = (0, 1, 4, 7, 11, 15)
STIMULUS = ("dry", "read", "write")
HEADER = Struct(f">{len(FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS) + len(CLOCK_FIELDS) + len(EXTRA) + 64}I")
PHASES = 3
REPETITIONS = 64
ARMS = len(PROFILES) * (1 + PHASES) + len(SINGLES)
PAGE_WIDTHS = (32, 128, 200, 216)
PAGE_ORDERS = (
    ("stride1024+64", 0x460040, 1024, 0),
    ("stride1024+1088", 0x460440, 1024, 0),
    ("stride2048+64", 0x460040, 2048, 0),
    ("repeat+64", 0x460040, 0, 0),
    ("repeat+1088", 0x460440, 0, 0),
    ("same-page-alternate", 0x460040, 0, 1024),
    ("reverse1024", 0x46FC40, -1024, 0),
    ("stride512+64", 0x460040, 512, 0),
)
PAGE_ARMS = len(PAGE_ORDERS) * len(PAGE_WIDTHS) * PHASES
REFILL_WIDTHS = (200, 32)
REFILL_PREFIXES = (0, 1, 2, 3, 4, 8, None)
REFILL_REPEATS = 2
REFILL_PROFILES = len(REFILL_PREFIXES) * 2
REFILL_ARMS = len(REFILL_WIDTHS) * REFILL_PROFILES * REFILL_REPEATS
HANDOFF_CASES = ((200, 1), (200, 2), (32, 2), (32, 3))
HANDOFF_NOPS = (-1, *range(9))
HANDOFF_ROWS = 4
HANDOFF_PLACEMENTS = ("same-page", "adjacent-page")
HANDOFF_DRY_NOPS = (-1, 0, 8)
HANDOFF_PROFILES = (
    tuple((place, nops) for place in HANDOFF_PLACEMENTS for nops in HANDOFF_NOPS)
    + tuple(("dry", nops) for nops in HANDOFF_DRY_NOPS)
)
HANDOFF_ARMS = len(HANDOFF_CASES) * len(HANDOFF_PROFILES) * REFILL_REPEATS
REGION_FIRST = (0x422800, 0x522800, 0x622800, 0x460800)
REGION_NOPS = (-1, 0, 1, 6, 7)
REGION_LEGS = tuple((page, slot) for page in HANDOFF_PLACEMENTS for slot in REGION_NOPS) + (("dry", -1),)
REGION_SHORT = tuple(
    (32, misses, first, place, nops)
    for misses in (2, 3) for first in REGION_FIRST for place, nops in REGION_LEGS
)
REGION_WIDE = tuple(
    (200, 2, first, place, -1) for first in REGION_FIRST for place in (*HANDOFF_PLACEMENTS, "dry")
)
REGION_PROFILES = len(REGION_SHORT) // 2
REGION_CASES = REGION_SHORT + REGION_WIDE
REGION_ARMS = len(REGION_CASES) * REFILL_REPEATS


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short SP row header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if h["magic"] not in (0x52575331, 0x52575031, 0x52465031, 0x52464831, 0x52485231):
        raise ValueError("expected RWS1, RWP1, RFP1, RFH1 or RHR1")
    page_order = h["magic"] == 0x52575031
    refill = h["magic"] == 0x52465031
    regions = h["magic"] == 0x52485231
    handoff = regions or h["magic"] == 0x52464831
    if regions:
        scope, parameter, arms, profiles, singles = "RHR1", 72, REGION_ARMS, REGION_PROFILES, 0
    elif handoff:
        scope, parameter, arms, profiles, singles = "RFH1", 68, HANDOFF_ARMS, len(HANDOFF_PROFILES), 0
    elif refill:
        scope, parameter, arms, profiles, singles = "RFP1", 67, REFILL_ARMS, REFILL_PROFILES, 0
    elif page_order:
        scope, parameter, arms, profiles, singles = "RWP1", 53, PAGE_ARMS, len(PAGE_ORDERS), 0
    else:
        scope, parameter, arms, profiles, singles = "RWS1", 51, ARMS, len(PROFILES), len(SINGLES)
    if info and (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, parameter, 0, scope):
        raise ValueError(f"expected the #1510 {scope} mailbox")
    phases = 1 if refill or handoff else PHASES
    size = HANDOFF_ROWS if handoff else REPETITIONS
    if (h["version"], h["count"], h["stride"], h["phases"], h["repetitions"],
        h["profiles"], h["singles"]) != (1, 2 * arms, ROW.size, phases, size, profiles, singles):
        raise ValueError(f"unexpected {scope} format")
    if h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * ROW.size:
        raise ValueError(f"invalid {scope} packet length")
    rows = []
    clock_end = len(ROW_FIELDS) + len(CLOCK_FIELDS)
    extra_end = clock_end + len(EXTRA)
    for index, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):clock_end], strict=True))
        r.update(zip(EXTRA, values[clock_end:extra_end], strict=True))
        r["clock"] = s
        visit, arm = divmod(index, arms)
        if visit:
            arm = arms - 1 - arm
        group, profile = divmod(arm, profiles)
        if regions:
            key = arm // REFILL_REPEATS
            width, misses, first, placement, cpu_nops = REGION_CASES[key]
            profile = key % profiles if width == 32 else key - len(REGION_SHORT)
            direction, repetitions, phase, mode, observed = int(placement != "dry"), HANDOFF_ROWS, 0, 1, True
            r["cpu_first"] = s["first"] & 0x1fffffff
            r["cpu_alias"] = s["second"] & 0x1fffffff
            if not r["errors"] and (s["first"], s["second"], s["store"]) != (
                0x80000000 | first, 0x80000000 | (first + 0x2000), 0x80000000 | h["cpu_sink"]
            ):
                raise ValueError(f"{scope} CPU demand plan differs at row {index + 1}")
        elif handoff:
            group, profile = divmod(arm // REFILL_REPEATS, len(HANDOFF_PROFILES))
            width, misses = HANDOFF_CASES[group]
            placement, cpu_nops = HANDOFF_PROFILES[profile]
            direction, repetitions, phase, mode, observed = int(placement != "dry"), HANDOFF_ROWS, 0, 1, True
        elif refill:
            width_index, profile = divmod(arm // REFILL_REPEATS, REFILL_PROFILES)
            misses, observed = REFILL_PREFIXES[profile // 2], bool(profile % 2)
            direction, width, repetitions, phase, mode = (1, REFILL_WIDTHS[width_index], REPETITIONS, 0, int(misses != 0))
        elif page_order:
            phase, width_index = divmod(group, len(PAGE_WIDTHS))
            direction, width, repetitions, mode = 1, PAGE_WIDTHS[width_index], REPETITIONS, 0
        else:
            single = group > PHASES
            if single:
                profile = SINGLES[profile]
            direction, width = PROFILES[profile]
            phase = max(0, group - 1) if not single else 0
            repetitions = 1 if single else REPETITIONS
            mode = int(group == 1)
        descriptors = repetitions if direction else 0
        if (r["visit"], r["arm"], r["profile"], r["mode"], r["direction"], r["width"],
            r["phase"], r["repetitions"], r["descriptors"], r["bytes"]) != (
                visit, arm, profile, mode, direction, width, phase,
                repetitions, descriptors, descriptors * width):
            raise ValueError(f"wrong {scope} reciprocal order at row {index + 1}")
        r["stimulus"] = f"{STIMULUS[direction]}{width}" if direction else "dry"
        r["cpu"] = "clean" if r["mode"] else "warm"
        r["polls"] = list(values[extra_end:])
        if s["stage"] & 2:
            r["offer"] = interval(s["offer_lo"], s["offer_hi"], s["edge_lo"], s["edge_hi"])
            r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
        if s["stage"] == 3:
            r["sp_complete"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
            r["cpu_loads"] = 8 * s["iterations"]
            counts = r["polls"][:repetitions]
            r["poll_histogram"] = dict(sorted(Counter(counts).items()))
            first_slot = h["issue_to_poll"] + phase
            r["first_clear_slots"] = [first_slot + (n - 1) * h["poll_period"] if n else None for n in counts]
        if refill or handoff:
            demand_lines = (r.get("cpu_first", h["cpu_first"]), r.get("cpu_alias", h["cpu_alias"]))
            r.update(prefix_misses=misses, observed=observed, repeat=arm % REFILL_REPEATS,
                     initial_demands=[
                         demand_lines[i % 2] + (0 if misses is None else 4 * (i // 2))
                         if misses is None or i < misses else h["cpu_hot"]
                         for i in range(8)
                     ])
            if observed and s["stage"] == 3:
                r["cpu_group"] = interval(s["reserved0"], s["reserved1"], s["release_lo"], s["release_hi"])
                r["cpu_group_count"] = (s["reserved1"] - s["reserved0"]) & 0xffffffff
                r["cpu_group_opening"] = interval(s["reserved0"], s["reserved0"], s["release_lo"], s["release_hi"])
        elif page_order:
            describe_page_order(r)
        if handoff:
            xor = 0xc00 if placement == "adjacent-page" else 0x400
            r.update(placement=placement, cpu_nops=cpu_nops, head_polls=r["polls"][:HANDOFF_ROWS],
                     source_addresses=[h["source"], h["source"] ^ xor] * 2 if direction else [])
        rows.append(r)
    if regions:
        comparisons = region_contrasts(rows)
    elif handoff:
        comparisons = handoff_contrasts(rows)
    else:
        comparisons = refill_contrasts(rows) if refill else page_contrasts(rows) if page_order else contrasts(rows)
    report = dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=comparisons)
    if page_order or refill or handoff:
        report["scope"] = scope
    return report


def describe_page_order(row):
    order, start, step, toggle = PAGE_ORDERS[row["profile"]]
    addresses = [(start + i * step) ^ (toggle if i % 2 else 0) for i in range(REPETITIONS)]
    row.update(order=order, source_start=start, source_step=step, source_xor=toggle,
               source_addresses=addresses)
    counts = {}
    for previous, address, polls in zip(addresses[:-1], addresses[1:], row["polls"][1:], strict=True):
        predecessor = "same" if previous >> 11 == address >> 11 else "different"
        offset = address & 0x7ff
        counts.setdefault(predecessor, {}).setdefault(offset, Counter())[polls] += 1
    row["polls_by_predecessor_and_offset"] = counts


def page_contrasts(rows):
    controls = {(r["visit"], r["width"], r["phase"]): r for r in rows if r["profile"] == 0}
    records = []
    for row in rows:
        control = controls.get((row["visit"], row["width"], row["phase"]))
        if row["profile"] == 0 or not control or any(r["errors"] or "sp_complete" not in r for r in (row, control)):
            continue
        control_indices = {address: i for i, address in enumerate(control["source_addresses"])}
        same_address = []
        for i, address in enumerate(row["source_addresses"]):
            if address not in control_indices:
                continue
            j = control_indices[address]
            same_address.append(dict(address=address, ordinals=[i, j],
                                     predecessors=[row["source_addresses"][i - 1] if i else None,
                                                   control["source_addresses"][j - 1] if j else None],
                                     polls=row["polls"][i] - control["polls"][j]))
        records.append(dict(visit=row["visit"], width=row["width"], phase=row["phase"],
                            order=row["order"], arms=[row["arm"], control["arm"]],
                            release=shared(row["release"], control["release"]),
                            offer=shared(row["offer"], control["offer"]),
                            equal_ri_before=row["ri_before"] == control["ri_before"],
                            count=delta(row["sp_complete"], control["sp_complete"]),
                            same_address=same_address, ordinal_poll_delta=[a - b for a, b in zip(row["polls"], control["polls"], strict=True)]))
    return records


def contrasts(rows):
    cohorts = {(r["visit"], r["repetitions"], r["phase"], r["mode"], r["profile"]): r for r in rows}
    records = []

    def compare(label, a, b):
        if not b or any(r["errors"] or "sp_complete" not in r for r in (a, b)):
            return
        records.append(dict(
            contrast=label, visit=a["visit"], arms=[a["arm"], b["arm"]], stimulus=a["stimulus"],
            phase=a["phase"], cpu=a["cpu"], repetitions=a["repetitions"],
            release=shared(a["release"], b["release"]), offer=shared(a["offer"], b["offer"]),
            equal_ri_before=a["ri_before"] == b["ri_before"],
            count=delta(a["sp_complete"], b["sp_complete"]),
            loads=a["cpu_loads"] - b["cpu_loads"],
        ))

    for key, a in cohorts.items():
        visit, repetitions, phase, cpu, profile = key
        if a["direction"]:
            compare("minus_local", a, cohorts.get((visit, repetitions, phase, cpu, 0)))
        if cpu:
            compare("clean_minus_warm", a, cohorts.get((visit, repetitions, phase, 0, profile)))
        if phase:
            compare("phase_minus_zero", a, cohorts.get((visit, repetitions, 0, cpu, profile)))
    return records


def refill_contrasts(rows):
    groups = {}
    for row in rows:
        if not row["errors"] and "sp_complete" in row:
            key = row["visit"], row["width"], row["prefix_misses"], row["observed"]
            groups.setdefault(key, []).append(row)

    comparisons = []
    for (visit, width, misses, observed), samples in groups.items():
        targets = []
        if misses != 0:
            prev = REFILL_PREFIXES[REFILL_PREFIXES.index(misses) - 1]
            targets.append(("previous_prefix", prev, observed))
        if observed:
            targets.append(("observer_cost", misses, False))
        for item in samples:
            for name, previous, observed_ref in targets:
                candidates = groups.get((visit, width, previous, observed_ref), ())
                ref = min(candidates, key=lambda r: (
                    shared(item["release"], r["release"]) is None,
                    item["ri_before"] != r["ri_before"], item["repeat"] != r["repeat"],
                ), default=None)
                if ref is None:
                    continue
                poll_delta = [a - b for a, b in zip(item["polls"], ref["polls"], strict=True)]
                record = dict(contrast=name, visit=visit, width=width, arms=[item["arm"], ref["arm"]],
                              misses=[misses, previous], observed=observed,
                              release=shared(item["release"], ref["release"]),
                              equal_ri_before=item["ri_before"] == ref["ri_before"],
                              complete_count=delta(item["sp_complete"], ref["sp_complete"]),
                              poll_delta=poll_delta, poll_total_delta=sum(poll_delta),
                              loads=item["cpu_loads"] - ref["cpu_loads"])
                if "cpu_group_count" in ref:
                    record["cpu_group_count"] = item["cpu_group_count"] - ref["cpu_group_count"]
                comparisons.append(record)
    return comparisons


def handoff_contrasts(rows):
    groups = {}
    for row in rows:
        if not row["errors"] and "cpu_group_count" in row:
            key = row["visit"], row["width"], row["prefix_misses"], row["placement"], row["cpu_nops"]
            groups.setdefault(key, []).append(row)

    comparisons = []
    for (visit, width, misses, placement, nops), samples in groups.items():
        targets = []
        if nops >= 0:
            slots = HANDOFF_DRY_NOPS if placement == "dry" else HANDOFF_NOPS
            targets.append(("phase_step", misses, placement, slots[slots.index(nops) - 1]))
        if placement == "adjacent-page":
            targets.append(("page_change", misses, "same-page", nops))
        if placement != "dry" and nops in HANDOFF_DRY_NOPS:
            targets.append(("live_minus_dry", misses, "dry", nops))
        if misses == (2 if width == 200 else 3):
            targets.append(("additional_miss", misses - 1, placement, nops))
        for item in samples:
            for kind, ref_misses, ref_place, ref_nops in targets:
                candidates = groups.get((visit, width, ref_misses, ref_place, ref_nops), ())
                ref = min(candidates, key=lambda r: (
                    shared(item["release"], r["release"]) is None,
                    item["ri_before"] != r["ri_before"],
                    item["repeat"] != r["repeat"],
                ), default=None)
                if ref is None:
                    continue
                comparisons.append(dict(
                    contrast=kind, visit=visit, width=width, arms=[item["arm"], ref["arm"]],
                    misses=[misses, ref_misses], placements=[placement, ref_place], nops=[nops, ref_nops],
                    release=shared(item["release"], ref["release"]),
                    equal_ri_before=item["ri_before"] == ref["ri_before"],
                    cpu_opening=delta(item["cpu_group_opening"], ref["cpu_group_opening"]),
                    cpu_group_count=item["cpu_group_count"] - ref["cpu_group_count"],
                    sp_complete=delta(item["sp_complete"], ref["sp_complete"]),
                    head_poll_delta=[a - b for a, b in zip(item["head_polls"], ref["head_polls"], strict=True)],
                ))
    return comparisons


def region_contrasts(rows):
    cohorts = {}
    for row in rows:
        if not row["errors"] and "cpu_group_count" in row:
            key = (row["visit"], row["width"], row["prefix_misses"], row["cpu_first"],
                   row["placement"], row["cpu_nops"])
            cohorts.setdefault(key, []).append(row)

    comparisons = []
    for (visit, width, misses, first, place, nops), samples in cohorts.items():
        controls = []
        if first != REGION_FIRST[0]:
            controls.append(("cpu_placement", REGION_FIRST[0], place))
        if place == "adjacent-page":
            controls.append(("sp_page_change", first, "same-page"))
        if place != "dry" and nops == -1:
            controls.append(("live_minus_dry", first, "dry"))
        for name, ref_first, ref_place in controls:
            for item in samples:
                candidates = cohorts.get((visit, width, misses, ref_first, ref_place, nops), ())
                ref = min(candidates, key=lambda r: (
                    shared(item["release"], r["release"]) is None,
                    shared(item["cpu_group_opening"], r["cpu_group_opening"]) is None,
                    item["ri_before"] != r["ri_before"], item["repeat"] != r["repeat"],
                ), default=None)
                if ref is None:
                    continue
                comparisons.append(dict(
                    contrast=name, visit=visit, width=width, misses=misses,
                    arms=[item["arm"], ref["arm"]], cpu_first=[first, ref_first],
                    source_placements=[place, ref_place], cpu_nops=nops,
                    offer=shared(item["offer"], ref["offer"]),
                    release=shared(item["release"], ref["release"]),
                    equal_ri_before=item["ri_before"] == ref["ri_before"],
                    matched_cpu_opening=shared(item["cpu_group_opening"], ref["cpu_group_opening"]),
                    cpu_opening_delta=delta(item["cpu_group_opening"], ref["cpu_group_opening"]),
                    cpu_group_count=item["cpu_group_count"] - ref["cpu_group_count"],
                    sp_complete=delta(item["sp_complete"], ref["sp_complete"]),
                    head_poll_delta=[a - b for a, b in zip(item["head_polls"], ref["head_polls"], strict=True)],
                ))
    return comparisons


def check(data):
    scope = data.get("scope", "RWS1")
    if data["errors"] or data["completed"] != data["count"] or any(r["errors"] for r in data["rows"]):
        bad = [(r["arm"], r["visit"], r["errors"]) for r in data["rows"] if r["errors"]]
        raise ValueError(f"{scope} completed {data['completed']}/{data['count']}, flags {data['errors']:#x}, rows {bad}")
    if (data["source"], data["step"], data["max_bytes"], data["local"], data["beam"],
        data["issue_to_poll"], data["poll_period"]) != (0x460040, 1024, 544, 0x400, 192, 3, 3):
        raise ValueError(f"{scope} placement or poll layout differs")
    hashes = {}
    for row in data["rows"]:
        s = row["clock"]
        n = row["repetitions"]
        key = row["profile"], row["width"], n
        if scope in ("RFP1", "RFH1", "RHR1"):
            key = row["direction"], row["width"], n
        if scope == "RWP1":
            last = row["source_addresses"][-1]
            if row["sp_dram"] != last + row["width"] or any(
                not 0x460000 <= address < 0x480000 or address & 7 or
                (address & 0x7ff) + row["width"] > 2048 for address in row["source_addresses"]
            ):
                raise ValueError(f"RWP1 source or final cursor differs at arm {row['arm']}")
        if scope == "RFP1" and (
            row["sp_dram"] != data["source"] + (n - 1) * data["step"] + row["width"] or
            row["sp_mem"] != data["local"] + row["width"] or
            (row["sp_rd"], row["sp_wr"], row["sp_pc"]) != (0xff8, 0xff8, data["sp_break"] + 4) or
            (row["observed"] and not 0 < row["cpu_group_count"] <= 2048) or
            (not row["observed"] and (s["reserved0"] or s["reserved1"])) or
            s["next"] != (0x80000000 | data["cpu_first" if row["prefix_misses"] is None else "cpu_hot"])
        ):
            raise ValueError(f"{scope} CPU prefix or final SP cursor at arm {row['arm']}")
        if scope in ("RFH1", "RHR1"):
            if row["direction"]:
                cursor = data["local"] + row["width"], row["source_addresses"][-1] + row["width"], 0xff8, 0xff8
            else:
                cursor = tuple(row[f"before_{f}"] for f in ("mem", "dram", "rd", "wr"))
            if (tuple(row[f"sp_{f}"] for f in ("mem", "dram", "rd", "wr")) != cursor or
                    row["sp_pc"] != data["sp_break"] + 4 or
                    not 0 < row.get("cpu_group_count", 0) <= 2048 or
                    s["next"] != (0x80000000 | data["cpu_hot"])):
                raise ValueError(f"{scope} CPU group or final cursor at arm {row['arm']}")
        payload = row["output_hash"], row["local_hash"], row["sum"]
        if (row["setup"] != 3 or s["stage"] != 3 or not s["iterations"] or row["groups"] != n or
            row["bad_payload"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["vi_h"] or row["vi_control"] != 0x13016 or row["vi_origin"] != data["scan"] or
            {row["dpc_start"], row["dpc_end"], row["dpc_current"]} != {data["command"]} or
            not all(row["polls"][:n]) or any(row["polls"][n:]) or
            (not row["direction"] and set(row["polls"][:n]) != {1}) or
            hashes.setdefault(key, payload) != payload):
            raise ValueError(f"{scope} witness mismatch in visit {row['visit']} arm {row['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        print(json.dumps(report, indent=2))
        check(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
