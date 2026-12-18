#!/usr/bin/env python3
"""Decode LoadBlock pressure and compare matched reciprocal launch phases."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER_NAMES = (
    "magic version count completed errors stride per_visit command command_end primer scan resident color depth "
    "sampler sampler_bytes end_offer_pc cpu_lw_pc rsp_start rsp_offer rsp_break cpu_a cpu_hot cpu_alias "
    "sp_source sp_dest groups descriptors phase end_age release_age sample_step stop_age "
    "vi_control vi_origin vi_width vi_vsync vi_hstart vi_vstart vi_x vi_y"
).split()
ROW_NAMES = (
    "visit bytes dxt source upload clean dma observer flags ri_before ri_after vi_before vi_after "
    "tmem_before tmem_at_close tmem_after command_hash source_hash source_guard close_mi close_dp close_sp "
    "drain_lo drain_hi dp_start dp_end dp_current dp_status raw_mi ack "
    "sp_status sp_pc sp_mem sp_dram sp_rd sp_wr sp_count sp_sum sp_overrun sp_hash sp_guards scan_hash "
    "resident0 resident1 copy0 copy1 color_guard depth_guard "
    "end first second watch mask match delay stage previous beam edge_lo edge_hi offer_lo offer_hi release_lo "
    "release_hi cpu_lo cpu_hi blocks next last_lo last_value last_hi hit_lo hit_value hit_hi "
    "open_tag0 open_tag1 close_tag0 close_tag1"
).split()
HEADER = Struct(">4s40I")
PLACEMENT_HEADER = Struct(">4s43I")
LENGTH_HEADER = Struct(">4s44I")
ROW = Struct(">78I")
PILOT_ROW = Struct(">72I")
CADENCE_ROW = Struct(">79I")
SPACING_PILOT_ROW = Struct(">81I")
SPACING_ROW = Struct(">82I")
PLACEMENT_ROW = Struct(">84I")
PILOT_FIELDS = {"tmem_at_close", "close_mi", "close_dp", "close_sp", "drain_lo", "drain_hi"}
OBSERVERS = ("quiet", "current", "irq", "mid-tmem", "sp-start", "sp-end")
PLACEMENT_OBSERVERS = (*OBSERVERS, "early-cpu", "late-cpu")
PLACEMENTS = (0x460000, 0x240000, 0x560000)
SP_LENGTHS = (0, 120, 128, 136, 144, 248, 256, 264, 320)
LENGTH_OBSERVERS = ("quiet", "early-cpu")
DMA = ("local", "read", "write")
CADENCES = ("local", "read", "alternate", "dense")
CPU_SPACING = ("warm", "full", "half-even", "quarter-even", "half-clustered")
MISS_SLOTS = (0, 0xff, 0x55, 0x11, 0x27)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def subtract(a, b):
    return a[0] - b[1], a[1] - b[0]


def anchored(row, lo, hi, anchor):
    return delta(row[lo], row[anchor + "_hi"]), delta(row[hi], row[anchor + "_lo"])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Short LoadBlock pressure header")
    placement = data.startswith(b"LCP4")
    length = data.startswith(b"LCP5")
    if length:
        header = LENGTH_HEADER
        header_names = (*HEADER_NAMES, "elapsed", "early_age", "ri_latency_before", "ri_latency_after")
    elif placement:
        header = PLACEMENT_HEADER
        header_names = (*HEADER_NAMES, "elapsed", "early_age", "late_age")
    else:
        header, header_names = HEADER, HEADER_NAMES
    if len(data) < header.size:
        raise ValueError("Short LoadBlock scope header")
    packet = dict(zip(header_names, header.unpack_from(data), strict=True))
    format_key = packet["magic"], packet["version"], packet["stride"]
    formats = {
        (b"LCP1", 2, ROW.size): (1540, ROW, ROW_NAMES, DMA),
        (b"LCP1", 1, PILOT_ROW.size): (1540, PILOT_ROW,
                                     [name for name in ROW_NAMES if name not in PILOT_FIELDS], DMA),
        (b"LCP2", 1, CADENCE_ROW.size): (1546, CADENCE_ROW, [*ROW_NAMES, "sp_reads"], CADENCES),
        (b"LCP3", 1, SPACING_PILOT_ROW.size): (1549, SPACING_PILOT_ROW,
                                        [*ROW_NAMES, "sp_reads", "miss_slots", "cpu_refills"], CADENCES[:2]),
        (b"LCP3", 2, SPACING_ROW.size): (1549, SPACING_ROW,
                                        [*ROW_NAMES, "sp_reads", "miss_slots", "cpu_refills", "cpu_period"], CADENCES[:2]),
        (b"LCP4", 1, PLACEMENT_ROW.size): (2425, PLACEMENT_ROW,
                                        [*ROW_NAMES, "sp_reads", "miss_slots", "cpu_refills", "cpu_period",
                                         "donor", "donor_guard"], CADENCES[:2]),
        (b"LCP5", 1, PLACEMENT_ROW.size): (2426, PLACEMENT_ROW,
                                        [*ROW_NAMES, "sp_reads", "miss_slots", "cpu_refills", "cpu_period",
                                         "sp_bytes", "donor_guard"], CADENCES[:2]),
    }
    if format_key not in formats:
        raise ValueError("Unknown LoadBlock pressure packet format")
    test_id, layout, names, dma_names = formats[format_key]
    progress = placement or length
    compact = progress and packet["count"] == 8
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (
            test_id, int(progress and not compact), 0):
        raise ValueError("Wrong LoadBlock pressure mailbox selector")
    if packet["count"] != (1 if compact else 2) * packet["per_visit"] or packet["completed"] > packet["count"]:
        raise ValueError("Invalid LoadBlock pressure row count")
    if len(data) != header.size + packet["completed"] * layout.size:
        raise ValueError("LoadBlock pressure byte count does not match the declared rows")
    packet["magic"] = packet["magic"].decode()
    rows = packet["rows"] = []
    observers = PLACEMENT_OBSERVERS if progress else OBSERVERS
    for words in layout.iter_unpack(data[header.size:]):
        r = dict(zip(names, words, strict=True))
        if r["observer"] >= len(observers) or r["dma"] >= len(dma_names):
            raise ValueError("Unknown observer or SP treatment")
        r["observer"] = observers[r["observer"]]
        r["dma"] = dma_names[r["dma"]]
        r["settled_tmem"] = (r["tmem_after"] - r["tmem_before"]) & 0xffffff
        r["end_open_count"] = anchored(r, "offer_lo", "offer_hi", "edge")
        r["release_open_count"] = anchored(r, "release_lo", "release_hi", "edge")
        r["cpu_count"] = anchored(r, "cpu_lo", "cpu_hi", "offer")
        r["cpu_loads"] = r["blocks"] * 8
        if packet["magic"] in ("LCP3", "LCP4", "LCP5"):
            if r["clean"] >= len(CPU_SPACING):
                raise ValueError("Unknown CPU spacing profile")
            r["cpu_profile"] = CPU_SPACING[r["clean"]]
            r.setdefault("cpu_period", 0)
        if progress:
            r["cpu_close_from_release"] = anchored(r, "cpu_hi", "cpu_hi", "release")
        if r["hit_hi"]:
            # An all-positive first poll gives a one-sided bound. A first
            # offer can precede an SP marker only after the HALT release.
            lo = delta(r["last_lo"], r["offer_hi"]) if r["last_hi"] else (
                delta(r["release_lo"], r["offer_hi"]) if r["observer"] in ("sp-start", "sp-end") else 0)
            r["event_count"] = lo, delta(r["hit_hi"], r["offer_lo"])
            r["left_censored"] = not bool(r["last_hi"])
        if r["observer"] in ("current", "irq", "sp-start", "sp-end") and not r["hit_hi"] and r.get("drain_hi"):
            r["event_count"] = delta(r["last_lo"] or r["offer_hi"], r["offer_hi"]), delta(r["drain_hi"], r["offer_lo"])
            r["left_censored"] = not bool(r["last_hi"])
            r["observer_closed_before_hit"] = True
        if r["observer"] == "mid-tmem" and r["hit_hi"]:
            r["cut_count"] = anchored(r, "hit_lo", "hit_hi", "offer")
            r["partial_tmem"] = (r["hit_value"] - r["tmem_before"]) & 0xffffff
        if r["observer"] == "sp-start" and r["hit_hi"]:
            r["busy_at_start_sample"] = bool(r["hit_value"] & 4)
        if r["observer"] == "sp-end" and "event_count" in r:
            r["sp_release_to_break_count"] = subtract(
                r["event_count"], anchored(r, "release_lo", "release_hi", "offer"))
        rows.append(r)
    return packet


def joint_phase(rows):
    phases = {}
    for aperture in ("end_open_count", "release_open_count"):
        opening = max(r[aperture][0] for r in rows)
        closing = min(r[aperture][1] for r in rows)
        if opening > closing:
            return None
        phases[aperture] = opening, closing
    return phases


def summarize(packet):
    if packet["magic"] == "LCP5":
        return summarize_length_steps(packet)
    if packet["magic"] == "LCP4":
        return summarize_placement(packet)
    rows = {(r["visit"], r["bytes"], r["observer"], r["clean"], r["dma"], r["upload"]): r
            for r in packet["rows"] if not r["flags"]}
    paired = {}
    for key, masked in rows.items():
        visit, width, observer, clean, dma, upload = key
        if upload:
            continue
        live = rows.get((*key[:-1], 1))
        if not live:
            continue
        phase = joint_phase((masked, live))
        name = f"{visit}/{width}/{observer}/{clean}/{dma}"
        pair = {"phase": phase, "tmem_upload_minus_nop": live["settled_tmem"] - masked["settled_tmem"],
                "loads_upload_minus_nop": live["cpu_loads"] - masked["cpu_loads"]}
        if "event_count" in live and "event_count" in masked and observer != "mid-tmem":
            pair["event_upload_minus_nop_count"] = subtract(live["event_count"], masked["event_count"])
            pair["has_censored_event"] = any(r["left_censored"] or r.get("observer_closed_before_hit") for r in (live, masked))
        if "partial_tmem" in live and "partial_tmem" in masked:
            pair["mid_upload_minus_nop"] = live["partial_tmem"] - masked["partial_tmem"]
            pair["mid_cuts_overlap"] = max(live["cut_count"][0], masked["cut_count"][0]) <= min(
                live["cut_count"][1], masked["cut_count"][1])
        base = rows.get((visit, width, observer, 0, "local", 0))
        base_live = rows.get((visit, width, observer, 0, "local", 1))
        if base and base_live and (clean or dma != "local"):
            pair["four_arm_phase"] = joint_phase((base, base_live, masked, live))
            pair["pressure_on_upload_minus_fetch_tmem"] = (
                pair["tmem_upload_minus_nop"] - (base_live["settled_tmem"] - base["settled_tmem"]))
            if "event_upload_minus_nop_count" in pair and "event_count" in base and "event_count" in base_live:
                pair["pressure_on_upload_minus_fetch_count"] = subtract(
                    pair["event_upload_minus_nop_count"], subtract(base_live["event_count"], base["event_count"]))
                pair["has_censored_event"] |= any(r["left_censored"] or r.get("observer_closed_before_hit") for r in (base, base_live))
        paired[name] = pair

    overlaps = {}
    for (visit, width, observer, clean, dma, upload), start in rows.items():
        if observer != "sp-start":
            continue
        stop = rows.get((visit, width, "sp-end", clean, dma, upload))
        cursor = rows.get((visit, width, "current", clean, dma, upload))
        mid = rows.get((visit, width, "mid-tmem", clean, dma, upload))
        if not stop or not cursor or not mid:
            continue
        phase = joint_phase((start, stop, cursor, mid))
        events = [start.get("event_count"), stop.get("event_count"),
                  cursor.get("event_count"), mid.get("cut_count")]
        if any(event is None for event in events):
            continue
        opening, closing, terminal, tmem = events
        overlaps[f"{visit}/{width}/{clean}/{dma}/{upload}"] = {
            "phase": phase, "offer_marker_count": opening, "sp_break_count": closing,
            "terminal_current_count": terminal, "tmem_cut_count": tmem,
            "tmem_before_cut": mid["partial_tmem"], "tmem_settled": mid["settled_tmem"],
            "sp_program_live_at_cut": bool(phase and opening[1] < tmem[0] and closing[0] > tmem[1]),
        }
    interactions = {}
    for visit, width, observer, clean, dma, upload in rows:
        if not clean or dma == "local" or not upload:
            continue
        keys = ((clean, dma), (clean, "local"), (0, dma), (0, "local"))
        arms = [[rows.get((visit, width, observer, cpu, sp, live)) for live in (0, 1)] for cpu, sp in keys]
        flattened = [r for pair in arms for r in pair]
        if any(r is None for r in flattened):
            continue
        phase = joint_phase(flattened)
        tmem = [real["settled_tmem"] - nop["settled_tmem"] for nop, real in arms]
        interaction = {"phase": phase, "tmem": tmem[0] - tmem[1] - tmem[2] + tmem[3]}
        if observer in ("current", "irq") and all("event_count" in r for r in flattened):
            spans = [subtract(real["event_count"], nop["event_count"]) for nop, real in arms]
            interaction["event_count"] = subtract(subtract(spans[0], spans[1]), subtract(spans[2], spans[3]))
            interaction["has_censored_event"] = any(r["left_censored"] or r.get("observer_closed_before_hit") for r in flattened)
        name = f"{visit}/{width}/{observer}/{dma}"
        if packet["magic"] in ("LCP3", "LCP4"):
            name += f"/{CPU_SPACING[clean]}"
        interactions[name] = interaction
    summary = {"pairs": paired, "overlap": overlaps, "interactions": interactions}
    if packet["magic"] == "LCP2":
        summary["cadence"] = compare_cadence(rows, paired, interactions)
    if packet["magic"] in ("LCP3", "LCP4"):
        summary["spacing"] = compare_cpu_spacing(rows, interactions)
    return summary


def summarize_length_steps(packet):
    rows = {(r["visit"], r["observer"], r["sp_bytes"], r["clean"], r["upload"]): r
            for r in packet["rows"] if not r["flags"]}
    effects = {}
    comparisons = {}
    full = packet["per_visit"] != packet["count"]
    for visit in range(packet["count"] // packet["per_visit"]):
        for observer in LENGTH_OBSERVERS:
            def cohort(a, b):
                keys = [(visit, observer, size, cpu, upload) for size in (a, b)
                        for cpu in (0, 1) for upload in ((0, 1) if full else (1,))]
                group = [rows.get(key) for key in keys]
                return group if all(group) else []

            def effect(a, b):
                group = cohort(a, b)
                if not group or (phase := joint_phase(group)) is None:
                    return None

                def arm(size, cpu, upload):
                    return rows[visit, observer, size, cpu, upload]

                def tmem(size, cpu):
                    live = arm(size, cpu, 1)["settled_tmem"]
                    return live - arm(size, cpu, 0)["settled_tmem"] if full else live

                warm = tmem(b, 0) - tmem(a, 0)
                refilling = tmem(b, 1) - tmem(a, 1)
                record = {
                    "phase": phase,
                    "cpu_loads": [r["cpu_loads"] for r in group],
                    "sp_overruns": [r["sp_overrun"] for r in group],
                    "refills_upload_delta": arm(b, 1, 1)["cpu_refills"] - arm(a, 1, 1)["cpu_refills"],
                    "cpu_close_from_release": [r["cpu_close_from_release"] for r in group],
                }
                if full:
                    record["refills_mask_delta"] = arm(b, 1, 0)["cpu_refills"] - arm(a, 1, 0)["cpu_refills"]
                if observer == "quiet":
                    record.update(sp_only_tmem=warm, sp_with_refills_tmem=refilling,
                                  interaction_tmem=refilling - warm, mask_adjusted=full)
                return record

            for size in SP_LENGTHS[1:]:
                if (record := effect(0, size)) is not None:
                    effects[f"{visit}/{observer}/{size}"] = record
            for lower, upper in zip(SP_LENGTHS, SP_LENGTHS[1:]):
                if upper - lower == 8 and (record := effect(lower, upper)) is not None:
                    comparisons[f"{visit}/{observer}/{lower}-{upper}"] = record
    return {"length_effects": effects, "eight_byte_steps": comparisons}


def summarize_placement(packet):
    rows = {(r["visit"], r["donor"], r["observer"], r["clean"], r["dma"], r["upload"]): r
            for r in packet["rows"] if not r["flags"]}
    contrasts = {}
    sp_effects = {}
    for visit, donor, observer, cpu, dma, upload in rows:
        if dma != "read":
            continue
        active = rows[visit, donor, observer, cpu, dma, upload]
        local = rows.get((visit, donor, observer, cpu, "local", upload))
        if not local:
            continue
        phase = joint_phase((local, active))
        if phase:
            key = (visit, donor, observer, cpu, upload)
            sp_effects[key] = (local, active)
            contrasts[f"{visit}/{donor:06x}/{observer}/{cpu}/{upload}"] = {
                "phase": phase,
                "loads_sp_minus_local": active["cpu_loads"] - local["cpu_loads"],
                "refills_sp_minus_local": active["cpu_refills"] - local["cpu_refills"],
                "tmem_sp_minus_local": active["settled_tmem"] - local["settled_tmem"],
                "cpu_close_from_release": [local["cpu_close_from_release"], active["cpu_close_from_release"]],
                "overruns": [local["sp_overrun"], active["sp_overrun"]],
            }
    placement_deltas = {}
    for (visit, donor, observer, cpu, upload), pair in sp_effects.items():
        reference = sp_effects.get((visit, PLACEMENTS[0], observer, cpu, upload))
        if donor == PLACEMENTS[0] or reference is None:
            continue
        phase = joint_phase((*pair, *reference))
        if phase:
            placement_deltas[f"{visit}/{donor:06x}/{observer}/{cpu}/{upload}"] = {
                "phase": phase,
                "loads_delta": pair[1]["cpu_loads"] - pair[0]["cpu_loads"]
                               - reference[1]["cpu_loads"] + reference[0]["cpu_loads"],
                "tmem_delta": pair[1]["settled_tmem"] - pair[0]["settled_tmem"]
                              - reference[1]["settled_tmem"] + reference[0]["settled_tmem"],
            }

    joint_deltas = {}
    settled = {}
    for donor in PLACEMENTS:
        source_rows = [r for r in packet["rows"] if r["donor"] == donor]
        # The common decoder compares each donor's mask, CPU and SP quartet.
        # Its LCP3 path labels the same warm and full CPU profiles.
        settled[f"{donor:06x}"] = summarize({**packet, "magic": "LCP3", "rows": source_rows})
    for donor in PLACEMENTS[1:]:
        for name, entry in settled[f"{donor:06x}"]["interactions"].items():
            ref_entry = settled[f"{PLACEMENTS[0]:06x}"]["interactions"].get(name)
            if ref_entry is None or not entry["phase"] or not ref_entry["phase"]:
                continue
            visit, _, observer, _, _ = name.split("/")
            cohort = [r for (v, place, obs, *_), r in rows.items()
                      if v == int(visit) and place in (donor, PLACEMENTS[0]) and obs == observer]
            phase = joint_phase(cohort)
            if phase:
                comparison = {"phase": phase, "joint_tmem_delta": entry["tmem"] - ref_entry["tmem"]}
                if "event_count" in entry and "event_count" in ref_entry:
                    comparison["joint_event_delta"] = subtract(entry["event_count"], ref_entry["event_count"])
                    comparison["has_censored_event"] = entry["has_censored_event"] or ref_entry["has_censored_event"]
                joint_deltas[f"{donor:06x}/{name}"] = comparison
    break_progress = {}
    for (visit, donor, observer, cpu, dma, upload), early in rows.items():
        if observer != "early-cpu":
            continue
        late = rows.get((visit, donor, "late-cpu", cpu, dma, upload))
        stop = rows.get((visit, donor, "sp-end", cpu, dma, upload))
        if not late or not stop or "sp_release_to_break_count" not in stop:
            continue
        phase = joint_phase((early, late, stop))
        if phase:
            irq = stop["sp_release_to_break_count"]
            break_progress[f"{visit}/{donor:06x}/{cpu}/{dma}/{upload}"] = {
                "phase": phase, "early_close": early["cpu_close_from_release"],
                "late_close": late["cpu_close_from_release"], "sp_break": irq,
                "brackets_break": early["cpu_close_from_release"][1] < irq[0] and
                                  irq[1] < late["cpu_close_from_release"][0],
                "loads": [early["cpu_loads"], late["cpu_loads"]],
            }
    return {"donors": settled, "sp_effects": contrasts, "placement_deltas": placement_deltas,
            "joint_placement_deltas": joint_deltas, "break_progress": break_progress}


def compare_cadence(rows, paired, interactions):
    results = {}
    for visit, width, observer, clean, dma, upload in rows:
        if dma not in ("alternate", "dense") or not upload:
            continue
        for reference in ("read", "alternate"):
            if dma == reference:
                continue
            names = [f"{visit}/{width}/{observer}/{clean}/{cadence}" for cadence in (dma, reference)]
            a, b = [paired.get(name) for name in names]
            if a is None or b is None:
                continue
            cohort = [rows[(visit, width, observer, clean, cadence, actual)]
                      for cadence in (dma, reference) for actual in (0, 1)]
            phase = joint_phase(cohort)
            contrast = {
                "phase": phase,
                "upload_minus_masked_tmem_delta": a["tmem_upload_minus_nop"] - b["tmem_upload_minus_nop"],
                "reads": [r["sp_reads"] for r in cohort],
                "overruns": [r["sp_overrun"] for r in cohort],
                "cpu_loads": [r["cpu_loads"] for r in cohort],
            }
            endpoint = "event_upload_minus_nop_count"
            if endpoint in a and endpoint in b:
                contrast["event_delta_count"] = subtract(a[endpoint], b[endpoint])
                contrast["has_censored_event"] = a["has_censored_event"] or b["has_censored_event"]
            if all("partial_tmem" in r for r in cohort):
                contrast["mid_phase"] = max(r["cut_count"][0] for r in cohort) <= min(
                    r["cut_count"][1] for r in cohort)
                contrast["mid_delta_tmem"] = a["mid_upload_minus_nop"] - b["mid_upload_minus_nop"]
            ia, ib = [interactions.get(f"{visit}/{width}/{observer}/{cadence}") for cadence in (dma, reference)]
            if clean and ia and ib:
                warm = [rows[(visit, width, observer, 0, cadence, actual)]
                        for cadence in (dma, reference) for actual in (0, 1)]
                contrast["interaction_phase"] = joint_phase((*cohort, *warm))
                contrast["interaction_delta_tmem"] = ia["tmem"] - ib["tmem"]
                if "event_count" in ia and "event_count" in ib:
                    contrast["interaction_delta_count"] = subtract(ia["event_count"], ib["event_count"])
            results[f"{names[0]}-{reference}"] = contrast
    return results


def compare_cpu_spacing(rows, interactions):
    results = {}
    for visit, width, observer, cpu, dma, upload in rows:
        if not cpu or dma != "read" or not upload:
            continue
        key = f"{visit}/{width}/{observer}/{dma}/{CPU_SPACING[cpu]}"
        joint = interactions.get(key)
        if joint is None:
            continue
        arms = tuple(rows[(visit, width, observer, mode, sp, real)]
                     for mode in (cpu, 0) for sp in ("local", "read") for real in (0, 1))
        result = dict(joint)
        result["no_sp_overrun"] = not any(r["sp_overrun"] for r in arms)
        for field in ("cpu_loads", "cpu_refills", "cpu_period", "sp_reads", "sp_overrun"):
            result[field] = {
                f"{r['cpu_profile']}/{r['dma']}/{r['upload']}": r[field] for r in arms
            }
        if cpu == CPU_SPACING.index("half-clustered"):
            even = CPU_SPACING.index("half-even")
            reference = interactions.get(f"{visit}/{width}/{observer}/{dma}/{CPU_SPACING[even]}")
            if reference:
                even_arms = [rows[(visit, width, observer, even, sp, real)]
                             for sp in ("local", "read") for real in (0, 1)]
                result["cluster_minus_even_phase"] = joint_phase((*arms, *even_arms))
                result["cluster_minus_even_no_sp_overrun"] = not any(
                    r["sp_overrun"] for r in (*arms, *even_arms))
                result["cluster_minus_even_tmem"] = joint["tmem"] - reference["tmem"]
                if "event_count" in joint and "event_count" in reference:
                    result["cluster_minus_even_event_count"] = subtract(joint["event_count"], reference["event_count"])
        results[key] = result
    return results


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"]:
        raise ValueError("LoadBlock pressure capture failed or is incomplete")
    rows = packet["rows"]
    n = packet["per_visit"]
    keys = ("bytes", "dxt", "source", "upload", "clean", "dma", "observer")
    placement = packet["magic"] == "LCP4"
    length = packet["magic"] == "LCP5"
    if placement:
        keys += ("donor",)
    if length:
        keys += ("sp_bytes",)
    if packet["count"] != n:
        for a, b in zip(rows[:n], reversed(rows[n:]), strict=True):
            if a["visit"] != 0 or b["visit"] != 1 or any(a[k] != b[k] for k in keys):
                raise ValueError("LoadBlock pressure reciprocal order mismatch")
    spacing = packet["magic"] in ("LCP3", "LCP4", "LCP5")
    if packet["magic"] == "LCP3":
        keys_seen = {(r["visit"], r["clean"], r["dma"], r["upload"], r["observer"]) for r in rows}
        if n != len(CPU_SPACING) * 2 * 2 * len(OBSERVERS) or len(keys_seen) != packet["count"]:
            raise ValueError("LCP3 missing or duplicated CPU spacing arm")
    if placement:
        actual = {(r["visit"], r["donor"], r["observer"], r["clean"], r["dma"], r["upload"]) for r in rows}
        if packet["count"] == n:
            expected = {(0, donor, "quiet", 1, dma, 1) for donor in PLACEMENTS for dma in ("local", "read")}
            expected.update(((0, PLACEMENTS[0], "quiet", 1, "local", 0),
                             (0, PLACEMENTS[0], "quiet", 0, "local", 1)))
        else:
            expected = {(v, donor, observer, cpu, dma, upload)
                        for v in range(2) for donor in PLACEMENTS for observer in PLACEMENT_OBSERVERS
                        for cpu in range(2) for dma in ("local", "read") for upload in range(2)}
        if len(rows) != len(expected) or actual != expected:
            raise ValueError("LCP4 missing or duplicated placement arm")
    if length:
        actual = {(r["visit"], r["observer"], r["sp_bytes"], r["clean"], r["upload"]) for r in rows}
        if packet["count"] == n:
            expected = {(0, "quiet", size, cpu, 1) for size in (0, 128, 136) for cpu in range(2)}
            expected.update((0, "quiet", 0, cpu, 0) for cpu in range(2))
        else:
            expected = {(v, observer, size, cpu, upload) for v in range(2) for observer in LENGTH_OBSERVERS
                        for size in SP_LENGTHS for cpu in range(2) for upload in range(2)}
        if len(rows) != len(expected) or actual != expected:
            raise ValueError("LCP5 missing or duplicated length arm")
        if packet["ri_latency_before"] != packet["ri_latency_after"]:
            raise ValueError("LCP5 RI_LATENCY changed")
    for r in rows:
        if r["flags"] or r["raw_mi"] & 0x21 != 0x21 or r["ack"] & 0x21 or r["sp_count"] != packet["descriptors"]:
            raise ValueError("LCP1 failed a per-visit guard")
        if packet["magic"] in ("LCP2", "LCP3", "LCP4", "LCP5"):
            n = packet["descriptors"]
            expected = {"local": 0, "read": n, "alternate": n // 2, "dense": n // 2}
            if (r["bytes"], r["dxt"], r["sp_reads"]) != (2048, 256, expected[r["dma"]]):
                raise ValueError("Unexpected LoadBlock descriptor count or upload shape")
        if spacing:
            mask = MISS_SLOTS[r["clean"]]
            period = 224 if packet["version"] == 2 and r["clean"] >= 2 else 0
            if (r["miss_slots"], r["cpu_refills"], r["cpu_period"]) != (
                    mask, r["blocks"] * mask.bit_count(), period):
                raise ValueError("LCP3 unexpected refill count")
        if placement or length:
            size = r["sp_bytes"] if length else 320
            donor = packet["sp_source"] if length else r["donor"]
            if r["donor_guard"] or r["dma"] == "read" and r["sp_dram"] != donor + 39 * 512 + size:
                raise ValueError("LoadBlock failed donor or terminal address witness")
            if length and ((size == 0) != (r["dma"] == "local") or size and r["sp_mem"] != 0x400 + size):
                raise ValueError("LCP5 SP descriptor or terminal local address mismatch")
            if length and r["observer"] == "early-cpu" and (r["close_mi"] & 1 or r["close_sp"] & 0x83 != 0x80):
                raise ValueError("LCP5 early CPU sample missed the live RSP window")
            age = {"early-cpu": packet["early_age"], "late-cpu": packet.get("late_age")}.get(
                r["observer"], packet["stop_age"])
            if delta(r["cpu_hi"], r["edge_hi"]) < age:
                raise ValueError("LoadBlock CPU window closed before its deadline")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true", help="include all unrounded Count stamps and guard values")
    parser.add_argument("--check", action="store_true", help="validate the completed reciprocal matrix")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    if args.check:
        check(packet)
    packet.update(summarize(packet))
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
