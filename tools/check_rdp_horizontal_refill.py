#!/usr/bin/env python3
"""Decode #1510 horizontal scanout and refill observations."""

import argparse
import json
import math
from pathlib import Path

from check_rdp_triangle_pipeline import interval, shared, signed, words
from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed errors count stride sampler live target predecessor scan "
    "beam first step cuts scan_hash_before scan_hash_after guard_before guard_after"
).split()
ROW = "visit mode cold age errors vi_control vi_origin vi_width vi_h vi_v vi_x vi_y vi_hsync".split()
DEVICE = "refresh sp_status ai_len ai_status mi pi si start end current dpc_status".split()
EDGES = ("prime", "before", "after")
EDGE = "last_lo last_value last_hi first_lo first_value first_hi".split()
SAMPLE = (
    "prime_open prime_close prime_value predecessor_value open close value consumed gate "
    "progress pre_tag post_tag reserved0 reserved1"
).split()
MODES = ("closed", "unshifted", "H_START +16", "H_START +32", "VI_ORIGIN +16")
PERIOD = 123.25
ROW_AGES = (1160, 1184, 1200, 1208, 1216, 1232, 1248, 1256, 1264, 1272, 1280, 1288)
END_AGES = (1200, 1208, 1216, 1248, 1256, 1264, 1272, 1280)
TRAIN_AGES = (1184, 1208, 1248, 1256, 1264, 1272)
HRE_GEOMETRIES = (*MODES[:4], "H_START +32, original end")
# Geometry, same-page prime, workload, openings.
HRE_GROUPS = (
    (0, False, "single", ROW_AGES), (0, True, "single", ROW_AGES),
    (1, False, "single", ROW_AGES), (1, True, "single", ROW_AGES),
    (2, False, "single", ROW_AGES), (2, True, "single", ROW_AGES),
    (3, False, "single", END_AGES), (4, False, "single", END_AGES),
    (0, False, "alternating", TRAIN_AGES), (0, False, "resident_tail", TRAIN_AGES),
    (1, False, "alternating", TRAIN_AGES), (1, False, "resident_tail", TRAIN_AGES),
)
HRE_PLAN = tuple(
    (group, cold, age)
    for group, (_, _, workload, ages) in enumerate(HRE_GROUPS)
    for age in ages
    for cold in ((0, 1) if workload == "single" else (1,))
)
HRP_AGES = (1176, 1184, 1192, 1200, 1208, 1232, 1248, 1256, 1264, 1272, 1280)
HRP_GAP_SLOTS = 18
HRP_REPEATS = 2
HRP_PLAN = tuple(
    ((geometry * 2 + gap) * 5 + replacements, geometry, HRP_GAP_SLOTS * gap,
     replacements, age, repeat)
    for geometry in range(2)
    for gap, ages in enumerate((HRP_AGES, TRAIN_AGES))
    for replacements in range(5)
    for age in ages
    for repeat in range(HRP_REPEATS)
)
VFW_ENDS = (0, 716, 744, 748, 752, 780)
VFW_AGES = (tuple(range(2600, 2665, 8)) + tuple(range(2720, 2785, 8)) +
            tuple(range(2840, 2905, 8)) + (2920,))
VFW_REPEATS = 2
VFW_PLAN = tuple(
    (mode, end, age, repeat)
    for mode, end in enumerate(VFW_ENDS)
    for age in VFW_AGES
    for repeat in range(VFW_REPEATS)
)


def point_age(stamp, reading):
    return interval(stamp, stamp, reading["last_lo"], reading["first_hi"])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    offset = len(HEADER) * 4
    if len(data) < offset:
        raise ValueError("short horizontal refill header")
    h = dict(zip(HEADER, words(data, 0, len(HEADER)), strict=True))
    row_and_end = h["magic"] == 0x48524531
    prefix = h["magic"] == 0x48525031
    final_fetch = h["magic"] == 0x56465731
    name, parameter = (("VFW1", 78) if final_fetch else ("HRP1", 63) if prefix else
                       ("HRE1", 61) if row_and_end else ("HVR1", 29))
    if mailbox is not None and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (
            1510, parameter, 0):
        raise ValueError(f"expected a #1510 {name} mailbox")
    fields = (
        ROW + [f"{stage}_{key}" for stage in ("pre", "post") for key in DEVICE]
        + [f"{edge}_edge_{key}" for edge in EDGES for key in EDGE] + SAMPLE
    )
    if final_fetch:
        expected = (0x56465731, 108, VFW_REPEATS, len(VFW_AGES), len(VFW_PLAN) * 2)
    elif prefix:
        expected = (0x48525031, 4, HRP_GAP_SLOTS, HRP_REPEATS, len(HRP_PLAN) * 2)
    elif row_and_end:
        expected = (0x48524531, h["target"] + 16, 5, 0, len(HRE_PLAN) * 2)
    else:
        expected = (0x48565231, 1160, 8, 17, 340)
    if (tuple(h[key] for key in ("magic", "first", "step", "cuts", "count")) != expected or
            (h["version"], h["stride"], h["beam"]) != (1, len(fields) * 4, 192)):
        raise ValueError(f"unsupported {name} header")
    if h["completed"] > h["count"] or len(data) != offset + h["completed"] * h["stride"]:
        raise ValueError(f"{name} size disagrees with visit count")
    if final_fetch:
        h["lead"] = h.pop("first")
        h["repeats"] = h.pop("step")
    elif prefix:
        h["tail_loads"] = h.pop("first")
        h["gap_slots"] = h.pop("step")
        h["repeats"] = h.pop("cuts")
    elif row_and_end:
        h["same_predecessor"] = h.pop("first")
        h["train_loads"] = h.pop("step")
        del h["cuts"]

    rows = []
    line_bounds = []
    for i in range(h["completed"]):
        row = dict(zip(fields, words(data, offset + i * h["stride"], len(fields)), strict=True))
        arm = i if i < h["count"] // 2 else h["count"] - 1 - i
        if final_fetch:
            mode, end, age, repeat = VFW_PLAN[arm]
            cold = 1
            row.update(arm=arm, h_end=end, repeat=repeat)
            if not row["errors"] and (row["vi_h"] != ((h["lead"] << 16 | end) if end else 0) or
                                      row["vi_origin"] != h["scan"]):
                raise ValueError(f"unexpected {name} VI geometry at arm {i}")
        elif prefix:
            mode, geometry, gap, replacements, age, repeat = HRP_PLAN[arm]
            cold, workload = 1, "prefix"
            row.update(arm=arm, mode_name=MODES[geometry], geometry=geometry, gap_slots=gap,
                       replacements=replacements, repeat=repeat, predecessor=h["predecessor"],
                       train_close=row.pop("reserved0"), train_sum=row.pop("reserved1"))
        elif row_and_end:
            mode, cold, age = HRE_PLAN[arm]
            geometry, same, workload, _ = HRE_GROUPS[mode]
            row.update(mode_name=HRE_GEOMETRIES[geometry], geometry=geometry,
                       predecessor=h["same_predecessor" if same else "predecessor"],
                       prime_kind="same_page" if same else "other_page", workload=workload,
                       train_close=row.pop("reserved0"), train_sum=row.pop("reserved1"))
        else:
            mode, cut_arm = divmod(arm, h["cuts"] * 2)
            cold, age = cut_arm % 2, h["first"] + cut_arm // 2 * h["step"]
            row["mode_name"] = MODES[mode]
        if (row["visit"], row["mode"], row["cold"], row["age"]) != (i // (h["count"] // 2), mode, cold, age):
            raise ValueError(f"unexpected {name} arm {i}")
        if row["progress"] == 3:
            before, after = ({key: row[f"{edge}_edge_{key}"] for key in EDGE} for edge in ("before", "after"))
            row["line_period"] = interval(after["last_lo"], after["first_hi"],
                                          before["last_lo"], before["first_hi"])
            row["opening_from_previous"] = point_age(row["open"], before)
            row["opening_from_following"] = point_age(row["open"], after)
            row["return_from_previous"] = point_age(row["close"], before)
            row["return_from_following"] = point_age(row["close"], after)
            row["elapsed"] = signed(row["close"], row["open"])
            if prefix or row_and_end:
                row["prime_group_count"] = signed(row["prime_close"], row["prime_open"])
                row["prime_to_open"] = signed(row["open"], row["prime_close"])
                if workload != "single":
                    row["train_return_from_previous"] = point_age(row["train_close"], before)
                    row["train_return_from_following"] = point_age(row["train_close"], after)
                    row["train_count"] = signed(row["train_close"], row["open"])
                    row["tail_count"] = signed(row["train_close"], row["close"])
            if not row["errors"]:
                line_bounds.append(row["line_period"])
        rows.append(row)

    # Both edges stay explicit. An intersection can narrow the uncertain
    # opening only if one measured line period fits every good visit.
    common_line = shared(*line_bounds) if line_bounds else None
    h["common_line_period"] = common_line
    for row in rows:
        if row["progress"] != 3:
            continue
        keys = ("opening", "return", "train_return") if "train_count" in row else ("opening", "return")
        for key in keys:
            from_previous = row[f"{key}_from_previous"]
            if common_line:
                from_following = row[f"{key}_from_following"]
                from_previous = shared(from_previous, [a + b for a, b in zip(from_following, common_line)])
            row[key] = from_previous
    return h, rows


PREFIX_METRICS = ("elapsed", "tail_count", "train_count")


def compare_vfw(rows):
    cohorts = {}
    for row in rows:
        if not row["errors"] and row.get("opening") is not None:
            key = (row["visit"], row["age"], row["pre_refresh"], row["post_refresh"])
            cohorts.setdefault(key, {}).setdefault(row["h_end"], []).append(row)

    contrasts = []
    edges = [(0, end) for end in VFW_ENDS[1:]]
    edges.extend(zip(VFW_ENDS[1:], VFW_ENDS[2:]))
    for (visit, age, before, after), group in sorted(cohorts.items()):
        for control, variant in edges:
            for base in group.get(control, ()):
                for probe in group.get(variant, ()):
                    phase = shared(base["opening"], probe["opening"])
                    if phase is not None:
                        contrasts.append(dict(
                            visit=visit, age=age, control_end=control, variant_end=variant,
                            ri=[before, after], repeats=[base["repeat"], probe["repeat"]],
                            opening=phase, control_elapsed=base["elapsed"],
                            variant_elapsed=probe["elapsed"], signed=probe["elapsed"] - base["elapsed"],
                        ))
    return dict(contrasts=contrasts)


def compare_hrp(rows):
    groups = {}
    for r in rows:
        if r["errors"] or r.get("opening") is None:
            continue
        key = (r["visit"], r["age"], r["gap_slots"], r["replacements"])
        groups.setdefault(key, ([], []))[r["geometry"]].append(r)

    visible = {}
    for (visit, age, gap, replacements), (closed, opened) in sorted(groups.items()):
        # Identify the RI stratum before comparing the two successive field visits.
        for cohort, (o, c) in enumerate(zip(
                sorted(opened, key=lambda r: (r["pre_refresh"], r["repeat"])),
                sorted(closed, key=lambda r: (r["pre_refresh"], r["repeat"])))):
            key = (visit, age, gap, replacements, cohort)
            visible[key] = dict(visit=visit, age=age, gap_slots=gap, replacements=replacements,
                                cohort=cohort, arms=[o["arm"], c["arm"]],
                                ri=[o["pre_refresh"], c["pre_refresh"]],
                                match=shared(o["opening"], c["opening"]),
                                first_close_match=shared(o["return"], c["return"]),
                                visible=[o[k] for k in PREFIX_METRICS], closed=[c[k] for k in PREFIX_METRICS],
                                signed={k: o[k] - c[k] for k in PREFIX_METRICS})

    contrasts = []
    for (visit, age, gap, replacements, cohort), row in visible.items():
        candidates = []
        if replacements:
            candidates.extend((("prefix-minus-resident", gap, 0), ("next-replacement", gap, replacements - 1)))
        if gap:
            candidates.append(("gap-minus-adjacent", 0, replacements))
        for name, peer_gap, peer_replacements in candidates:
            peer = visible.get((visit, age, peer_gap, peer_replacements, cohort))
            if peer is None:
                continue
            phase = shared(row["match"], peer["match"]) if row["match"] and peer["match"] else None
            close = (shared(row["first_close_match"], peer["first_close_match"])
                     if row["first_close_match"] and peer["first_close_match"] else None)
            ri = row["ri"] + peer["ri"]
            contrasts.append(dict(
                visit=visit, age=age, gap_slots=gap, replacements=replacements, cohort=cohort,
                comparison=name, ri=ri, arms=row["arms"] + peer["arms"], match=phase, first_close_match=close,
                same_initial_ri=len(set(ri)) == 1,
                signed={k: row["signed"][k] - peer["signed"][k] for k in PREFIX_METRICS},
            ))
    return dict(visible_pairs=list(visible.values()), contrasts=contrasts)


def compare_hre(rows):
    valid = {(r["visit"], r["age"], r["mode"], r["cold"]): r
             for r in rows if not r["errors"] and r["progress"] == 3 and r["opening"] is not None}
    contrasts = []
    plans = (
        ("same_minus_other_closed", 1, 0), ("same_minus_other_open", 3, 2),
        ("same_minus_other_shift16", 5, 4),
        ("open_minus_closed_other", 2, 0), ("open_minus_closed_same", 3, 1),
        ("shift16_minus_closed_other", 4, 0), ("shift16_minus_closed_same", 5, 1),
        ("early_minus_late_end", 7, 6), ("shifted_minus_ordinary_lead_same_end", 7, 2),
        ("late_end_minus_closed", 6, 0), ("early_end_minus_closed", 7, 0),
    )
    visits = sorted({key[:2] for key in valid})
    for visit, age in visits:
        for name, variant, control in plans:
            legs = [valid.get((visit, age, group, cold))
                    for group in (variant, control) for cold in (1, 0)]
            if any(leg is None for leg in legs):
                continue
            vm, vh, cm, ch = legs
            contrasts.append(dict(
                visit=visit, age=age, comparison=name,
                match=shared(*(r["opening"] for r in legs)),
                variant=[vm["elapsed"], vh["elapsed"]], control=[cm["elapsed"], ch["elapsed"]],
                cold_signed=vm["elapsed"] - cm["elapsed"],
                resident_signed=vh["elapsed"] - ch["elapsed"],
                signed=(vm["elapsed"] - vh["elapsed"]) - (cm["elapsed"] - ch["elapsed"]),
                ri=[r["pre_refresh"] for r in legs],
            ))

    trains = []
    for visit, age in visits:
        legs = [valid.get((visit, age, group, 1)) for group in (10, 11, 8, 9)]
        if any(leg is None for leg in legs):
            continue
        va, vr, ca, cr = legs
        train = dict(visit=visit, age=age, match=shared(*(r["opening"] for r in legs)),
                     ri=[r["pre_refresh"] for r in legs])
        for key in ("elapsed", "tail_count", "train_count"):
            train[key] = dict(open_alternating=va[key], open_resident_tail=vr[key],
                              closed_alternating=ca[key], closed_resident_tail=cr[key],
                              alternating_open_minus_closed=va[key] - ca[key],
                              resident_tail_open_minus_closed=vr[key] - cr[key],
                              interaction=(va[key] - ca[key]) - (vr[key] - cr[key]))
        trains.append(train)
    return dict(contrasts=contrasts, trains=trains)


def compare(rows):
    index = {(r["visit"], r["age"], r["mode"], r["cold"]): r
             for r in rows if not r["errors"] and r["progress"] == 3 and r["opening"] is not None}
    pairs = []
    for (visit, age, mode, cold), miss in index.items():
        hit = index.get((visit, age, mode, 0))
        if not cold or hit is None:
            continue
        phase = shared(miss["opening"], hit["opening"])
        pairs.append(dict(visit=visit, age=age, mode=mode, mode_name=MODES[mode],
                          resident=hit["elapsed"], miss=miss["elapsed"],
                          refill_minus_resident=miss["elapsed"] - hit["elapsed"],
                          match=phase, resident_open=hit["opening"], miss_open=miss["opening"],
                          ri=[r["pre_refresh"] for r in (hit, miss)]))
    by_arm = {(r["visit"], r["age"], r["mode"]): r for r in pairs}
    contrasts = []
    for row in pairs:
        if not row["match"]:
            continue
        for baseline in (0, 1):
            if row["mode"] <= baseline:
                continue
            peer = by_arm.get((row["visit"], row["age"], baseline))
            if peer is None or not peer["match"]:
                continue
            phase = shared(row["match"], peer["match"])
            contrasts.append(dict(visit=row["visit"], age=row["age"], mode=row["mode"],
                                  mode_name=MODES[row["mode"]], baseline=MODES[baseline],
                                  signed=row["refill_minus_resident"] - peer["refill_minus_resident"],
                                  match=phase, ri=peer["ri"] + row["ri"]))
    return dict(pairs=pairs, contrasts=contrasts)


def centroid(rows):
    """Describe positive excess at the inherited period, without fitting its value."""
    weighted = [(sum(r["match"]) / 2, r["signed"]) for r in rows if r["match"] and r["signed"] > 0]
    if not weighted:
        return None
    angles = [(age * math.tau / PERIOD, weight) for age, weight in weighted]
    x = sum(math.cos(angle) * weight for angle, weight in angles)
    y = sum(math.sin(angle) * weight for angle, weight in angles)
    return dict(count=len(weighted), midpoint_modulo=math.atan2(y, x) % math.tau * PERIOD / math.tau,
                concentration=math.hypot(x, y) / sum(weight for _, weight in weighted))


def summarize(pairs):
    arms, contrasts = pairs["pairs"], pairs["contrasts"]
    summary = {}
    for mode, name in enumerate(MODES):
        typed = [r for r in arms if r["mode"] == mode]
        against_closed = [r for r in contrasts if r["mode"] == mode and r["baseline"] == MODES[0]]
        summary[name] = dict(
            arms=len(typed), matched=sum(bool(r["match"]) for r in typed),
            refill_minus_resident=sorted({r["refill_minus_resident"] for r in typed}),
            minus_closed=sorted({r["signed"] for r in against_closed if r["match"]}),
            positive_excess_midpoints=centroid(against_closed),
        )
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete guest guards")
    parser.add_argument("--json", type=Path, help="also export all raw observations and signed pairs")
    args = parser.parse_args()
    h, rows = decode(args.packet.read_bytes())
    if h["magic"] == 0x56465731:
        pairs = compare_vfw(rows)
        summary = dict(matched_contrasts=len(pairs["contrasts"]),
                       matched_cuts=len({(r["age"], r["control_end"], r["variant_end"])
                                         for r in pairs["contrasts"]}))
    elif h["magic"] == 0x48525031:
        pairs = compare_hrp(rows)
        summary = dict(visible_pairs=len(pairs["visible_pairs"]), contrasts=len(pairs["contrasts"]),
                       matched_pairs=sum(bool(r["match"]) for r in pairs["visible_pairs"]),
                       matched_contrasts=sum(bool(r["match"]) for r in pairs["contrasts"]),
                       matched_ri_contrasts=sum(bool(r["match"]) and r["same_initial_ri"] for r in pairs["contrasts"]))
    elif h["magic"] == 0x48524531:
        pairs = compare_hre(rows)
        summary = dict(contrasts=len(pairs["contrasts"]), trains=len(pairs["trains"]),
                       matched_contrasts=sum(bool(r["match"]) for r in pairs["contrasts"]),
                       matched_trains=sum(bool(r["match"]) for r in pairs["trains"]))
    else:
        pairs = compare(rows)
        summary = summarize(pairs)
    if args.json:
        args.json.write_text(json.dumps(dict(header=h, rows=rows, summary=summary, **pairs), indent=2) + "\n")
    print(json.dumps(dict(header=h, summary=summary), indent=2))
    if args.check and (h["errors"] or h["completed"] != h["count"] or any(r["errors"] for r in rows)):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
