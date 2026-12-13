#!/usr/bin/env python3
"""Check incremental RSP END offers and independent RDP completion under VI."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">46I")
TRIAL = struct.Struct(">236I")
PHASES = (114, 242)
LONG_PROFILES = range(4, 12)
SHADED_SCANOUT = 12
SURFACE_OFFSET = 0x400000
CUTS = (16384, 49152, 98304, 750000)
AXES = tuple(product(range(3), PHASES, (False, True), (False, True), (False, True)))
MI_SP, MI_DP, PENDING, BUSY = 1, 0x20, 0x600, 0x740
EVENTS = ("promotion", "break", "terminal", "raw_dp")
PRODUCER = ("release_to_end_1", "release_to_end_2", "release_to_end_3",
            "release_to_end_4", "release_to_break")
CONSUMER = ("final_end_to_terminal", "final_end_to_dp", "break_to_terminal",
            "break_to_dp", "terminal_to_dp")
VI_REGS = {0: 0x13016, 2: 320, 3: 1023, 6: 525, 7: 3093, 8: 0x0c150c15,
           9: 0, 10: 0x002501ff, 12: 512, 13: 1024}


def interval_minus(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a is not None and b is not None else None


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def envelope(values):
    values = [v for v in values if v is not None]
    return [min(v[0] for v in values), max(v[1] for v in values)] if values else None


def unread(sample, row):
    current = sample["current"]
    end = row["expected"][-1]
    if sample["end"] != end:
        return None
    if not row["wrap"]:
        return end - current if row["upper"] <= current <= end else None
    if row["successor"] <= current <= end:
        return end - current
    if row["upper"] <= current <= row["old_end"]:
        return row["old_end"] - current + end - row["successor"]
    return None


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * TRIAL.size:
        raise ValueError(f"Unexpected RSP offer packet length {len(raw)}")
    hdr = HEADER.unpack_from(raw)
    version = hdr[1]
    if hdr[0] != 0x524f4631 or version not in range(1, SHADED_SCANOUT + 1) or hdr[2] != 1 or hdr[7] != TRIAL.size:
        raise ValueError("RSP offer packet header")
    data = dict(zip(("setup", "tv", "ram", "complete", "stride", "upper", "lower", "old_bytes",
                     "next_bytes", "color", "depth", "scan", "text_words"), hdr[3:16], strict=True))
    data.update(vi=hdr[16:30], initial=hdr[30:38], final=hdr[38:])
    rows = []
    for (visit, phase, draw, wrap, visible), raw_words in zip(
            AXES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        words = iter(raw_words)

        def fields(names):
            return {name: next(words) for name in names.split()}

        def take(n):
            return [next(words) for _ in range(n)]

        def state():
            return dict(count=take(2), **fields("beam start end current status sp mi"))

        row = fields("sequence errors phase visible wrap draw epoch h_start")
        row.update(visit=visit, key=(phase, draw, wrap, visible), upper=data["upper"],
                   old_end=data["upper"] + data["old_bytes"])
        if version == SHADED_SCANOUT:
            row["scanout"] = wrap
        row["successor"] = data["lower"] if row["wrap"] else row["old_end"]
        row["expected"], row["log"] = take(4), take(6)
        row.update(fields("color_hash depth_hash guards old_color next_color background old_z next_z "
                          "background_z sp_ack dp_ack final_pc upper_hash lower_hash"))
        row.update(line=take(2), release=take(2), previous_line=next(words), new_line=next(words))
        row["pre"] = state()
        row["cuts"] = [dict(target=due, **state()) for due in CUTS]
        row["settled"] = state()

        def event():
            previous, first = state(), state()
            return dict(previous=previous, first=first,
                        bracket=[max(row["release"][0], previous["count"][0]), first["count"][1]]
                        if first["count"][1] else None)

        row["offers"] = [event() for _ in range(4)]
        row["events"] = {name: event() for name in EVENTS}
        for cut in row["cuts"]:
            cut["unread"] = unread(cut, row)
        row["break_unread"] = unread(row["events"]["break"]["first"], row)
        end = row["offers"][-1]["bracket"]
        breaks, terminal, irq = (row["events"][k]["bracket"] for k in ("break", "terminal", "raw_dp"))
        times = {f"release_to_end_{i + 1}": interval_minus(e["bracket"], row["release"])
                 for i, e in enumerate(row["offers"])}
        times.update(release_to_break=interval_minus(breaks, row["release"]),
                     final_end_to_terminal=interval_minus(terminal, end),
                     final_end_to_dp=interval_minus(irq, end), break_to_terminal=interval_minus(terminal, breaks),
                     break_to_dp=interval_minus(irq, breaks), terminal_to_dp=interval_minus(irq, terminal))
        row["timing"] = times
        row["pending_after_lower_end"] = any(
            e["first"]["status"] & PENDING == PENDING and
            row["upper"] <= e["first"]["current"] < row["old_end"]
            for e in row["offers"][2:]
        ) if row["wrap"] else None
        rows.append(row)
    return dict(**data, version=version, rows=rows)


def witnesses(row):
    return tuple(row[k] for k in ("upper_hash", "lower_hash", "color_hash", "depth_hash",
                                 "old_color", "next_color", "old_z", "next_z"))


def idle(dev):
    return ((dev[0] & 0xd) == 1 and not dev[1] & (BUSY | 3) and not dev[2] and
            not dev[3] & 0xc0000000 and not (dev[4] | dev[5]) & 3 and not dev[6] & 0x37)


def functional(data):
    if (data["setup"], data["tv"], data["complete"]) != (0, 1, len(AXES)):
        return [f"Setup {data['setup']:#x}, {data['complete']} of {len(AXES)} trials"]
    errors = []
    if (data["vi"][1] != data["scan"] or any(data["vi"][i] != v for i, v in VI_REGS.items()) or
            (data["old_bytes"], data["next_bytes"]) != (3456, 3464) or
            data["lower"] + data["next_bytes"] > data["upper"]):
        errors.append("Draw layout or VI geometry")
    if not idle(data["initial"]) or not idle(data["final"]):
        errors.append("Idle device state")
    recipes = {}
    for r in data["rows"]:
        phase, draw, wrap, visible = r["key"]
        label = f"{r['visit']} {phase} draw={draw} wrap={wrap} visible={visible}"
        index = PHASES.index(phase) * 8 + draw * 4 + wrap * 2 + visible
        if r["visit"] & 1:
            index = 15 - index
        if (r["sequence"] != r["visit"] * 16 + index + 1 or r["errors"] or
                (r["phase"], r["draw"], r["wrap"], r["visible"]) != r["key"] or
                r["h_start"] != (0x006c02ec if visible else 0) or
                r["previous_line"] & 0x3fe != phase - 2 or r["new_line"] & 0x3fe != phase or
                r["line"][1] != r["epoch"] or not 0 < (r["line"][1] - r["line"][0]) & 0xffffffff < 256):
            errors.append(f"{label}: reciprocal visit, setup or beam")
        upper, successor, old_end = r["upper"], r["successor"], r["old_end"]
        expected = [upper + 1728, old_end, successor + 1728, successor + data["next_bytes"]]
        if r["expected"] != expected or r["log"] != expected + [2095104, 0x62da]:
            errors.append(f"{label}: producer offer or scalar work log")
        prior, end = r["pre"], expected[-1]
        settled = r["settled"]
        if (not 640 <= r["release"][0] <= r["release"][1] <= 896 or prior["mi"] & (MI_SP | MI_DP) or
                prior["sp"] & 0xd != 1 or prior["status"] & (BUSY | 3) or
                settled["start"] != (successor if wrap else upper) or
                (settled["end"], settled["current"]) != (end, end) or settled["status"] & (BUSY | 3) or
                settled["mi"] & (MI_SP | MI_DP) != MI_SP | MI_DP or
                r["sp_ack"] & (MI_SP | MI_DP) != MI_DP or r["dp_ack"] & (MI_SP | MI_DP) or
                any(r["events"][k]["bracket"] is None for k in EVENTS)):
            errors.append(f"{label}: state, interrupt edges or ACK")
        for cut in r["cuts"]:
            slack = 1280 if cut["target"] == CUTS[-1] else 768
            if not cut["target"] <= cut["count"][0] <= cut["count"][1] <= cut["target"] + slack:
                errors.append(f"{label}: fixed checkpoint {cut['target']} aperture")
        if r["guards"] or (r["background"], r["background_z"]) != (0x296b, 0xfffc):
            errors.append(f"{label}: background or surface guards")
        marks = r["old_color"], r["next_color"], r["old_z"], r["next_z"]
        if draw:
            if 0x296b in marks[:2] or marks[0] == marks[1] or 0xfffc in marks[2:]:
                errors.append(f"{label}: both render footprints")
        elif marks != (0x296b, 0x296b, 0xfffc, 0xfffc):
            errors.append(f"{label}: NOP surface")
        if recipes.setdefault(draw, witnesses(r)) != witnesses(r):
            errors.append(f"{label}: matched command and surface hashes")
    return errors


def contrasts(rows):
    pair_index = {(r["visit"], *r["key"]): r for r in rows}
    result = []
    for visit, phase, draw, wrap in product(range(3), PHASES, (False, True), (False, True)):
        blank, visible = (pair_index[visit, phase, draw, wrap, v] for v in (False, True))
        byte_deltas = [b["unread"] - a["unread"] if a["unread"] is not None and b["unread"] is not None
                       else None for a, b in zip(blank["cuts"], visible["cuts"], strict=True)]
        result.append(dict(visit=visit, phase=phase, draw=draw, wrap=wrap,
                           visible_minus_blank={k: interval_minus(visible["timing"][k], blank["timing"][k])
                                                for k in (*PRODUCER, *CONSUMER)},
                           visible_minus_blank_unread=byte_deltas))
    return result


def references(boots):
    if any(functional(d) for d in boots):
        raise ValueError("Reference hardware has setup or functional errors")
    rows = {}
    for d in boots:
        for r in d["rows"]:
            rows.setdefault(r["key"], []).append(r)
    return rows


def compare(rows, refs, errors):
    results = []
    for r in rows:
        phase, draw, wrap, visible = r["key"]
        label = dict(visit=r["visit"], phase=phase, draw=draw, wrap=wrap, visible=visible)
        physical = refs[r["key"]]
        if any(witnesses(p) != witnesses(r) for p in physical):
            errors["functional"].append(dict(**label, reason="Physical command or surface witness"))
        ranks = dict(**label, timing={}, checkpoints=[])
        results.append(ranks)
        for group, metrics in (("producer", PRODUCER), ("consumer", CONSUMER if draw else ())):
            for metric in metrics:
                expected = envelope([p["timing"][metric] for p in physical])
                measured = r["timing"][metric]
                ranks["timing"][metric] = dict(observed=measured, physical=expected,
                                                observed_minus_physical=interval_minus(measured, expected))
                if expected is not None and (measured is None or not overlaps(measured, expected)):
                    errors[group].append(dict(**label, metric=metric, observed=measured, physical=expected))
        if draw and wrap and all(p["pending_after_lower_end"] for p in physical) and not r["pending_after_lower_end"]:
            errors["backlog"].append(dict(**label, reason="No sampled live wrap with both valid flags"))
        for i, cut in enumerate(r["cuts"]):
            complete = [p["cuts"][i] for p in physical]
            expected = [p["unread"] for p in complete if p["unread"] is not None]
            band = [min(expected), max(expected)] if expected else None
            measured = cut["unread"]
            ranks["checkpoints"].append(dict(target=cut["target"], observed=measured, physical=band,
                                            observed_minus_physical=interval_minus([measured, measured], band)
                                            if measured is not None else None))
            if (draw and len(expected) == len(complete) and band[0] > 0 and
                    all(not p["mi"] & MI_DP for p in complete) and
                    (measured is None or not measured or cut["mi"] & MI_DP)):
                errors["backlog"].append(dict(**label, target=cut["target"], observed=measured, physical=band))
    return results


def compare_visibility(pairs, boots, errors):
    physical = {}
    for boot in boots:
        for pair in contrasts(boot["rows"]):
            if pair["draw"]:
                physical.setdefault((pair["phase"], pair["wrap"]), []).append(pair["visible_minus_blank"])
    results = []
    for pair in pairs:
        if not pair["draw"]:
            continue
        key = (pair["phase"], pair["wrap"])
        label = {k: pair[k] for k in ("visit", "phase", "wrap")}
        values = {}
        for metric in CONSUMER:
            measured = pair["visible_minus_blank"][metric]
            expected = envelope([r[metric] for r in physical[key]])
            values[metric] = dict(observed=measured, physical=expected,
                                  observed_minus_physical=interval_minus(measured, expected))
            if expected is not None and (measured is None or not overlaps(measured, expected)):
                errors.append(dict(**label, metric=metric, observed=measured, physical=expected))
        results.append(dict(**label, timing=values))
    return results


def median_misses(outliers):
    groups = {}
    for row in outliers:
        key = tuple(row.get(name) for name in ("phase", "draw", "wrap", "visible", "metric"))
        groups.setdefault(key, []).append(row)
    misses = []
    half = len({key[0] for key in AXES}) // 2
    for visit in groups.values():
        missing = any(row["observed"] is None for row in visit)
        early = sum(row["observed"] is not None and row["observed"][1] < row["physical"][0] for row in visit)
        late = sum(row["observed"] is not None and row["observed"][0] > row["physical"][1] for row in visit)
        if missing or max(early, late) > half:
            misses.extend(visit)
    return misses


def shaded_contrasts(rows):
    groups = {}
    for row in rows:
        key = row["visit"], row["phase"], row.get("scanout", row["wrap"])
        groups.setdefault(key, {})[row["draw"], row["visible"]] = row["timing"]
    for (visit, phase, wrap), by_mode in groups.items():
        effects = {}
        for metric in CONSUMER:
            off, read, z, both = (by_mode[key][metric] for key in ((0, 0), (0, 1), (1, 0), (1, 1)))
            read_without_z = interval_minus(read, off)
            read_with_z = interval_minus(both, z)
            effects[metric] = dict(read_without_z=read_without_z, read_with_z=read_with_z,
                                   z_without_read=interval_minus(z, off), z_with_read=interval_minus(both, read),
                                   interaction=interval_minus(read_with_z, read_without_z))
        yield dict(visit=visit, phase=phase, wrap=wrap, effects=effects)


def shaded_scanout(rows):
    lookup = {(r["visit"], r["phase"], r["draw"], r["visible"], r["scanout"]): r for r in rows}
    results = []
    for visit, phase, z, read in product(range(3), PHASES, (0, 1), (0, 1)):
        a, b = (lookup[visit, phase, z, read, visible] for visible in (False, True))
        a_age, b_age = (release_age(r) for r in (a, b))
        a_end, b_end = (r["offers"][-1]["bracket"] for r in (a, b))
        results.append(dict(visit=visit, phase=phase, z=bool(z), image_read=bool(read),
                            release_age=(a_age, b_age), common_release=overlaps(a_age, b_age),
                            final_end=(a_end, b_end), common_final_end=bool(a_end and b_end and overlaps(a_end, b_end)),
                            visible_minus_blank={k: interval_minus(b["timing"][k], a["timing"][k])
                                                 for k in (*PRODUCER, *CONSUMER)},
                            unread=[y["unread"] - x["unread"] if x["unread"] is not None and y["unread"] is not None
                                    else None for x, y in zip(a["cuts"], b["cuts"], strict=True)]))
    return results


def shaded_scanout_interactions(pairs):
    lookup = {(r["visit"], r["phase"], r["z"], r["image_read"]): r for r in pairs}
    for visit, phase in product(range(3), PHASES):
        arms = [lookup[visit, phase, z, read] for z, read in product((False, True), repeat=2)]
        anchors = [age for arm in arms for age in arm["release_age"]]
        endpoints = [age for arm in arms for age in arm["final_end"]]
        common_release = max(a[0] for a in anchors) <= min(a[1] for a in anchors)
        common_end = all(endpoints) and max(a[0] for a in endpoints) <= min(a[1] for a in endpoints)
        effects = {}
        for k in CONSUMER:
            off, read, z, both = (a["visible_minus_blank"][k] for a in arms)
            delta_a, delta_b = interval_minus(read, off), interval_minus(both, z)
            effects[k] = dict(image_read_without_z=delta_a, image_read_with_z=delta_b,
                              z_without_read=interval_minus(z, off), z_with_read=interval_minus(both, read),
                              interaction=interval_minus(delta_b, delta_a))
        yield dict(visit=visit, phase=phase, common_release=common_release, common_final_end=common_end,
                   effects=effects)


def release_age(row):
    return [row["release"][0], row["release"][1] + ((row["line"][1] - row["line"][0]) & 0xffffffff)]


def long_profile(version):
    bits = version - LONG_PROFILES.start
    return bool(bits & 1), bool(bits & 4), bool(bits & 2)


def matched_profiles(data, baseline):
    version, baseline_version = data["version"], baseline["version"]
    if not all(v in LONG_PROFILES for v in (version, baseline_version)):
        raise ValueError("A matched profile pair needs two narrow-long profiles")
    near, color_high, depth_high = long_profile(version)
    ref_near, ref_color_high, ref_depth_high = long_profile(baseline_version)
    clear_pair = near != ref_near and (color_high, depth_high) == (ref_color_high, ref_depth_high)
    placement_pair = near == ref_near and version != baseline_version
    if not (clear_pair or placement_pair):
        raise ValueError("A matched profile pair must vary only depth clear or placement")
    if any(p["complete"] != len(AXES) for p in (data, baseline)):
        raise ValueError("Both profiles must contain all visits")
    fixed = ("upper", "lower", "old_bytes", "next_bytes", "scan", "text_words", "tv", "ram")
    if (any(data[key] != baseline[key] for key in fixed)
            or any(data["vi"][i] != baseline["vi"][i] for i in range(14) if i != 4)):
        raise ValueError("Producer layout, surfaces or VI programming changed")
    shifts = dict(color=(color_high - ref_color_high) * SURFACE_OFFSET,
                  depth=(depth_high - ref_depth_high) * SURFACE_OFFSET)
    if any(data[surface] - baseline[surface] != delta for surface, delta in shifts.items()):
        raise ValueError("Unexpected surface relocation")

    matched = []
    cohorts = {}
    for row, ref in zip(data["rows"], baseline["rows"], strict=True):
        identity = ("key", "visit", "phase", "expected", "upper_hash", "lower_hash")
        if any(row[key] != ref[key] for key in identity):
            raise ValueError("Visits, beam phase, END values or display commands changed")
        if placement_pair and (witnesses(row) != witnesses(ref) or row["guards"] or ref["guards"]):
            raise ValueError("Placement changed the render witnesses")
        opening = release_age(row), release_age(ref)
        final_end = row["offers"][-1]["bracket"], ref["offers"][-1]["bracket"]
        timing = {key: interval_minus(value, ref["timing"][key]) for key, value in row["timing"].items()}
        matched.append(dict(visit=row["visit"], key=row["key"], release_age=opening,
                            overlapping_release=overlaps(*opening), final_end=final_end,
                            overlapping_final_end=all(value is not None for value in final_end)
                            and overlaps(*final_end), timing=timing))
        cohort = row["visit"], row["phase"], row["wrap"]
        cohorts.setdefault(cohort, []).extend(opening)

    effects = []
    for row, ref in zip(shaded_contrasts(data["rows"]), shaded_contrasts(baseline["rows"]), strict=True):
        cohort = row["visit"], row["phase"], row["wrap"]
        opening = cohorts[cohort]
        overlap = max(age[0] for age in opening) <= min(age[1] for age in opening)
        delta = {metric: {effect: interval_minus(value, ref["effects"][metric][effect])
                          for effect, value in values.items()}
                 for metric, values in row["effects"].items()}
        effects.append(dict(visit=cohort[0], phase=cohort[1], wrap=cohort[2],
                            overlapping_release=overlap, effects=delta))
    return dict(baseline_version=baseline_version, baseline_color=baseline["color"],
                baseline_depth=baseline["depth"], shifts=shifts, clear_pair=clear_pair,
                placement_pair=placement_pair, arms=matched, contrasts=effects)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, nargs=2, metavar=("COLD_A", "COLD_B"))
    parser.add_argument("--matched-profile", type=Path, metavar="BASELINE",
                        help="report signed differences against a matched narrow-long depth profile")
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if data["version"] != 1:
        version = data["version"]
        data["geometry"] = ("wide", "narrow", "longer_span")[min(version, 4) - 2]
        near, color_high, depth_high = long_profile(version) if version in LONG_PROFILES else (False,) * 3
        data["depth_clear"] = 0 if near else 0xfffc
        data["relocated_color"] = color_high
        data["relocated_depth"] = depth_high
        data["split_depth"] = depth_high and not color_high
        if args.matched_profile:
            data["matched_profile"] = matched_profiles(data, decode(args.matched_profile.read_bytes()))
        data["shaded_contrasts"] = list(shaded_contrasts(data["rows"])) if data["complete"] == len(AXES) else []
        if version == SHADED_SCANOUT and data["complete"] == len(AXES):
            for contrast in data["shaded_contrasts"]:
                contrast["scanout"] = contrast.pop("wrap")
            data["visible_pairs"] = shaded_scanout(data["rows"])
            data["scanout_interactions"] = list(shaded_scanout_interactions(data["visible_pairs"]))
        for row in data["rows"]:
            row.update(z=bool(row["draw"]), image_read=bool(row["visible"]))
        print(json.dumps(data, indent=2))
        return bool(data["setup"] and not args.report_only)
    if args.matched_profile:
        parser.error("--matched-profile requires a narrow-long depth profile")
    errors = dict(functional=functional(data), producer=[], backlog=[], consumer=[], scanout=[])
    data["errors"] = errors
    data["visible_pairs"] = contrasts(data["rows"])
    if args.reference:
        raw = [p.read_bytes() for p in args.reference]
        if raw[0] == raw[1]:
            parser.error("The two references must come from independent cold boots")
        hardware = [decode(p) for p in raw]
        refs = references(hardware)
        if not errors["functional"]:
            data["comparison"] = compare(data["rows"], refs, errors)
            data["scanout_comparison"] = compare_visibility(data["visible_pairs"], hardware, errors["scanout"])
            data["visit_timing_outliers"] = {}
            for key in ("producer", "consumer", "scanout"):
                data["visit_timing_outliers"][key] = errors[key]
                errors[key] = median_misses(errors[key])
    print(json.dumps(data, indent=2))
    return bool(any(errors.values()) and not args.report_only)


if __name__ == "__main__":
    raise SystemExit(main())
