#!/usr/bin/env python3
"""Decode and compare DPC admission and retirement from a post-yield checkpoint."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">24I")
ROW = struct.Struct(">212I")
VISITS = 4
MODES = ("held_wrap", "held_linear", "drained_wrap", "live_wrap", "live_linear")
WRITES = ("yield", "hold", "old_start", "old_end", "resume", "next_start", "next_end", "release")
DEADLINES = dict(zip(WRITES, (1536, 384, 640, 896, 2432, 2816, 3072, 4096), strict=True))
STATES = ("entry", "pre_old", "post_old", "yielded", "resumed",
          "post_start", "post_end", "cut", "open", "settled")
STAGING = ("post_old", "yielded", "resumed", "post_start", "post_end", "cut")
EVENTS = ("latches_clear", "entered_successor", "terminal_current", "raw_dp")
VISIBLE = ("start", "end", "current", "status", "mi", "sp", "beam")
GCLK, PENDING, FREEZE, MI_DP = 8, 0x600, 2, 0x20
SIZE = HEADER.size + VISITS * len(MODES) * ROW.size
POLL = struct.Struct(">3I")
SCORED_SIZE = SIZE + 4 + VISITS * len(MODES) * POLL.size
WARMUP_SIZE = SCORED_SIZE + ROW.size
LAYOUT_HEADER = struct.Struct(">8I")
LAYOUT_SAMPLE = struct.Struct(">3I")
LAYOUT_SIZE = WARMUP_SIZE + LAYOUT_HEADER.size + (1 + VISITS * len(MODES)) * LAYOUT_SAMPLE.size
CADENCE_SAMPLE = struct.Struct(">6I")
CADENCE_SIZE = LAYOUT_SIZE + (1 + VISITS * len(MODES)) * CADENCE_SAMPLE.size
CADENCE_PROFILES = ("fixed_conflict", "fixed_disjoint", "conflict_first", "disjoint_first")
CADENCE_GUARD = 0x650d716d
POLL_STEP = 192
LAYOUT_POLL_STEP = 256


def diff(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def read_state(values):
    return dict(count=list(values[:2]), **dict(zip(VISIBLE, values[2:], strict=True)))


def event_predicates(s, trial, linear):
    entered = (not s["status"] & PENDING and s["end"] == trial["next_end"]
               and trial["next_start"] + (8 if linear else 0) <= s["current"] <= trial["next_end"])
    return (not s["status"] & PENDING, entered,
            entered and s["current"] == trial["next_end"], bool(s["mi"] & MI_DP))


def read_trial(r, old_start):
    trial = dict(zip(("sequence", "completed", "sp_edges", "sp_ack", "dp_ack",
                      "old_hash", "next_hash", "color_hash", "depth_hash", "color_errors",
                      "guards", "old_end", "next_start", "next_end", "old_pixel",
                      "next_pixel", "background"), r[1:18], strict=True))
    mode = MODES[r[0]]
    trial["mode"] = mode
    interpreted = iter(r[18:])
    trial["writes"] = {k: dict(count=[next(interpreted), next(interpreted)],
                               address=next(interpreted), value=next(interpreted)) for k in WRITES}
    trial["states"] = {k: read_state([next(interpreted) for _ in range(9)]) for k in STATES}
    trial["events"] = {}
    for index, name in enumerate(EVENTS):
        last, first = (read_state([next(interpreted) for _ in range(9)]) for _ in range(2))
        bounded = bool(first["count"][1]) and not event_predicates(last, trial, "linear" in mode)[index]
        bounds = [last["count"][0], first["count"][1]] if bounded else None
        trial["events"][name] = dict(last=last, first=first, bracket=bounds,
                                      from_release=diff(bounds, trial["writes"]["release"]["count"])
                                      if bounds else None)
    end = trial["events"]["terminal_current"]["bracket"]
    irq = trial["events"]["raw_dp"]["bracket"]
    entered = trial["events"]["entered_successor"]["bracket"]
    trial["terminal_to_dp"] = diff(irq, end) if irq and end else None
    trial["successor_to_terminal"] = diff(end, entered) if end and entered else None
    live = mode != "drained_wrap"
    cut = trial["states"]["cut"]
    trial["unread_old_at_cut"] = trial["old_end"] - cut["current"] if (
        live and old_start <= cut["current"] <= trial["old_end"]) else None
    return trial


def decode(raw):
    sizes = {1: SIZE, 2: SCORED_SIZE, 3: WARMUP_SIZE, 4: LAYOUT_SIZE, 5: CADENCE_SIZE, 7: WARMUP_SIZE}
    if len(raw) not in sizes.values():
        raise ValueError(f"Invalid post-yield wrap packet size ({len(raw)} bytes)")
    h = HEADER.unpack_from(raw)
    if (h[0] != 0x52505731 or h[2] != 1 or h[6:8] != (VISITS, len(MODES)) or
            sizes.get(h[1]) != len(raw)):
        raise ValueError("Invalid post-yield wrap packet header")
    runs = []
    rows = ROW.iter_unpack(raw[HEADER.size:SIZE])
    polls = POLL.iter_unpack(raw[SIZE + 4:SCORED_SIZE]) if h[1] >= 2 else None
    late = struct.unpack_from(">I", raw, SIZE)[0] if polls is not None else None
    if late not in (None, 0, 1) or (h[1] == 7 and late):
        raise ValueError("Invalid late-observer selector")
    for visit in range(VISITS):
        for i in range(len(MODES)):
            r = next(rows)
            poll = next(polls) if polls is not None else None
            if not any(r):
                continue
            if r[0] != i:
                raise ValueError(f"Unexpected mode in visit {visit + 1}")
            trial = read_trial(r, h[8])
            trial["visit"] = visit + 1
            if poll is not None:
                trial["poll"] = dict(zip(("first", "max_lag", "samples"), poll, strict=True))
            runs.append(trial)
    if len(runs) != h[5]:
        raise ValueError("Trial records do not match the numbered attempt count")
    result = dict(version=h[1], late=late, setup=h[3], tv=h[4], attempts=h[5], old_start=h[8], lower=h[9],
                  old_bytes=h[10], next_bytes=h[11], frame=h[12], depth=h[13], old_hash=h[14], next_hash=h[15],
                  device_entry=dict(zip(("sp", "dp", "mi", "ai", "ai_len", "pi", "si", "vi"),
                                        h[16:24], strict=True)), trials=runs)
    if h[1] == 7:
        result["poll_steps"] = [193] * 7 + [185]
    if h[1] >= 3:
        warmup = ROW.unpack_from(raw, SCORED_SIZE)
        if h[3] in (1, 2):
            if any(warmup):
                raise ValueError("Unexpected warmup record before initialization")
            result["warmup"] = None
        elif warmup[:2] == (MODES.index("drained_wrap"), 0):
            result["warmup"] = read_trial(warmup, h[8])
        else:
            raise ValueError("Invalid drained-wrap warmup record")
    if h[1] in (4, 5):
        profile, source, snapshot, tag, errors, ai_control, ri_before, ri_after = LAYOUT_HEADER.unpack_from(
            raw, WARMUP_SIZE)
        names = CADENCE_PROFILES if h[1] == 5 else ("conflict", "disjoint")
        if (not 1 <= profile <= len(names) or late or snapshot != 0x802670d0 + ((profile - 1) & 1) * 16
                or source != 0x802690d0):
            raise ValueError("Invalid cache observer placement")
        samples = [dict(zip(("mi", "snapshot_word", "stack"), sample, strict=True)) for sample in
                   LAYOUT_SAMPLE.iter_unpack(raw[WARMUP_SIZE + LAYOUT_HEADER.size:LAYOUT_SIZE])]
        for row in runs:
            row["cache_sample"] = samples[row["sequence"]]
        result["cache_layout"] = dict(profile=names[profile - 1], source=source,
                                      snapshot=snapshot, source_index=source & 0x1ff0,
                                      snapshot_index=snapshot & 0x1ff0, tag=tag, errors=errors,
                                      ai_control=ai_control, ri_refresh=[ri_before, ri_after], warmup=samples[0])
        if h[1] == 5:
            first, alternating = (profile - 1) & 1, profile >= 3
            cadence = []
            for mi_c, mi_d, word_c, word_d, stores, next_target in CADENCE_SAMPLE.iter_unpack(raw[LAYOUT_SIZE:]):
                counts = [0, 0]
                counts[first] = (stores + 1) // 2 if alternating else stores
                counts[1 - first] = stores // 2 if alternating else 0
                cadence.append(dict(mi=[mi_c, mi_d], words=[word_c, word_d], stores=stores,
                                    stores_by_target=counts, next_target=next_target))
            for row in runs:
                row["cadence"] = cadence[row["sequence"]]
            result["cache_layout"].update(alternating=alternating, cadence_warmup=cadence[0])
    return result


def functional(data):
    if (data["setup"], data["tv"], data["attempts"]) != (0, 1, VISITS * len(MODES)):
        return [f"Fixture setup {data['setup']} or incomplete sweep ({data['attempts']})"]
    errors = []
    layout = data.get("cache_layout")
    step = LAYOUT_POLL_STEP if layout else POLL_STEP
    if layout and layout["errors"]:
        errors.append(f'{layout["errors"]} snapshot tag, cache guard or stack checks failed')
    if data["version"] == 5:
        def check_sample(cadence, expected_stores):
            writes = cadence["stores_by_target"]
            expected_next = layout["snapshot"] ^ (0x30 if layout["alternating"] and expected_stores & 1 else 0)
            return (cadence["stores"] == expected_stores and cadence["next_target"] == expected_next
                    and all(word == (layout["tag"] ^ mi if n else CADENCE_GUARD)
                            and (mi != 0xffffffff if n else mi == 0xffffffff)
                            for word, mi, n in zip(cadence["words"], cadence["mi"], writes, strict=True)))

        samples = [(f'visit {r["visit"]} {r["mode"]}', r["cadence"], r["poll"]["samples"] - 1)
                   for r in data["trials"] if r["completed"]]
        for label, cadence, stores in samples:
            if not check_sample(cadence, stores):
                errors.append(f"{label}: cadence store count, final target or both target tags")
    base, low = data["old_start"], data["lower"]
    for row in data["trials"]:
        mode, visit = row["mode"], row["visit"]
        prefix = f"visit {visit} {mode}"
        slot = MODES.index(mode)
        if not visit & 1:
            slot = len(MODES) - 1 - slot
        linear, drained = "linear" in mode, mode == "drained_wrap"
        held = not mode.startswith("live_")
        old_end = base + (0 if drained else data["old_bytes"])
        start = old_end if linear else low
        end = start + data["next_bytes"]
        expected = ((0xa4040010, 1), (0xa410000c, 8 if held else 0), (0xa4100000, base),
                    (0xa4100004, old_end), (0xa4040010, 5),
                    (0, 0) if linear else (0xa4100000, start), (0xa4100004, end),
                    (0xa410000c, 4 if held else 0))
        if (row["sequence"] != (visit - 1) * len(MODES) + 1 + slot
                or (row["old_end"], row["next_start"], row["next_end"]) != (old_end, start, end)
                or (row["old_hash"], row["next_hash"]) != (
                    2166136261 if drained else data["old_hash"], data["next_hash"])):
            errors.append(f"{prefix}: visit order, addresses or command hashes")
        for (name, w), (reg, word) in zip(row["writes"].items(), expected, strict=True):
            lo, hi = w["count"]
            limit = 128 if layout and name == "old_end" else 96
            if (w["address"], w["value"]) != (reg, word) or not (
                    DEADLINES[name] <= lo <= hi <= DEADLINES[name] + limit):
                errors.append(f"{prefix}: {name} write or issue aperture")
        s = row["states"]
        if "poll" in row:
            first, lag, samples = (row["poll"][key] for key in ("first", "max_lag", "samples"))
            if not samples or not 0 <= s["open"]["count"][0] - first <= lag < step:
                errors.append(f"{prefix}: observer missed a poll slot")
        if (row["completed"], row["sp_edges"], row["sp_ack"], row["dp_ack"] & MI_DP,
                row["color_errors"], row["guards"], row["old_pixel"], row["next_pixel"],
                row["background"]) != (1, 2, 0, 0, 0, 0, 0x2223 if drained else 0xf801, 0x003f, 0x2223):
            errors.append(f"{prefix}: interrupt acknowledgement, pixels or guards")
        if (s["yielded"]["sp"] & 0x34f) != 0x143 or (s["resumed"]["sp"] & 0x34f) != 0x343:
            errors.append(f"{prefix}: yielded or final SP witness")
        if (s["cut"]["end"] != end or s["cut"]["count"][1] > row["writes"]["release"]["count"][1]
                or s["settled"]["current"] != end or not s["settled"]["mi"] & MI_DP
                or s["settled"]["status"] & (PENDING | FREEZE)):
            errors.append(f"{prefix}: cut or settled DPC/MI")
        for i, name in enumerate(EVENTS):
            e = row["events"][name]
            if not e["first"]["count"][1] or not event_predicates(e["first"], row, linear)[i]:
                errors.append(f"{prefix}: missing {name}")
    return errors


def projection(state, *, exact=False):
    # Preserve the raw bit. Hardware's otherwise-identical cut permits both GCLK phases.
    return tuple(state[k] if exact or k != "status" else state[k] & ~GCLK for k in VISIBLE)


def timing(row):
    return {**{name: e["from_release"] for name, e in row["events"].items()},
            "successor_to_terminal": row["successor_to_terminal"],
            "terminal_to_dp": row["terminal_to_dp"]}


def extent(rows):
    return [min(v[0] for v in rows), max(v[1] for v in rows)]


def summary(data):
    out = {}
    for mode in MODES:
        runs = [r for r in data["trials"] if r["mode"] == mode]
        if not runs:
            continue
        keys = tuple(timing(runs[0]))
        all_times = [timing(r) for r in runs]
        out[mode] = dict(
            cuts=[dict(r["states"]["cut"], unread_old=r["unread_old_at_cut"]) for r in runs],
            release_timing={k: extent([r[k] for r in all_times if r[k]])
                            if any(r[k] for r in all_times) else None for k in keys},
        )
        if data["version"] >= 2:
            out[mode]["polls"] = [dict(r["poll"], opening=r["states"]["open"]["count"]) for r in runs]
    return out


def compare(data, references):
    if any(functional(ref) for ref in references):
        raise ValueError("A reference packet failed its fixture checks")
    layout = ("old_start", "lower", "old_bytes", "next_bytes", "frame", "depth", "old_hash", "next_hash")
    if any(any(data[k] != ref[k] for k in layout) for ref in references):
        raise ValueError("Reference list, color or depth placement differs")
    by_mode = {name: [row for ref in references for row in ref["trials"] if row["mode"] == name]
               for name in MODES}
    comparison = []
    for row in data["trials"]:
        refs = by_mode[row["mode"]]
        cut = row["states"]["cut"]
        state_refs = [r for r in refs if projection(r["states"]["cut"]) == projection(cut)]
        exact_cuts = sum(projection(r["states"]["cut"], exact=True) == projection(cut, exact=True) for r in refs)
        kept = [r for r in state_refs if (r["old_end"], r["next_start"], r["next_end"],
                                         r["old_hash"], r["next_hash"]) == (
                                             row["old_end"], row["next_start"], row["next_end"],
                                             row["old_hash"], row["next_hash"]) and all(
            (w["address"], w["value"]) == (r["writes"][name]["address"], r["writes"][name]["value"])
            for name, w in row["writes"].items())]
        first_stage = None
        for stage in STAGING:
            here = projection(row["states"][stage])
            if all(projection(r["states"][stage]) != here for r in refs):
                first_stage = stage
                break
        signed, missed = {}, []
        if kept:
            for name, bounds in timing(row).items():
                relevant = [b for r in kept if (b := timing(r)[name])]
                if not relevant:
                    continue
                ref = extent(relevant)
                if bounds:
                    signed[name] = diff(bounds, ref)
                if not bounds or bounds[0] > ref[1] or bounds[1] < ref[0]:
                    missed.append(name)
        comparison.append(dict(mode=row["mode"], visit=row["visit"], matched=len(kept),
                               state_matches=len(state_refs), exact_state_matches=exact_cuts,
                               first_staging_difference=first_stage, first_timing_difference=missed[0] if missed else None,
                               timing_issues=missed, signed_count_differences=signed))
    return comparison


def compare_cache_pair(conflict, disjoint, names=("conflict", "disjoint")):
    if functional(conflict) or functional(disjoint):
        raise ValueError("Both cache profiles must pass their fixture checks")
    first, second = conflict["cache_layout"], disjoint["cache_layout"]
    def idle_device_state(report):
        ready = dict(report["device_entry"])
        # The primer reinitializes DPC. Compare the post-primer ENTRY per arm.
        del ready["dp"]
        # AI_STATUS's unused bits vary even at AI_LEN=0.
        ready["ai"] &= 0xc0000000
        return ready

    matching_device_entry = idle_device_state(conflict) == idle_device_state(disjoint)
    matching_stack = first["warmup"]["stack"] == second["warmup"]["stack"]
    same_ai_control = first["ai_control"] == second["ai_control"]
    matching_refresh = all((a ^ b) & ~(1 << 16) == 0
                           for a, b in zip(first["ri_refresh"], second["ri_refresh"], strict=True))
    indexed = {(r["visit"], r["mode"]): r for r in disjoint["trials"]}
    output = []
    for row in conflict["trials"]:
        control = indexed[row["visit"], row["mode"]]
        c, d = row["states"]["cut"], control["states"]["cut"]
        writes = {key: [r["writes"][key]["count"] for r in (row, control)]
                  for key in ("release", "old_end", "next_end", "resume")}
        openings = {key: [max(a[0], b[0]), min(a[1], b[1])] for key, (a, b) in writes.items()}
        launch = openings["release"]
        matching_state = (projection(c) == projection(d) and
                          projection(row["states"]["entry"]) == projection(control["states"]["entry"]))
        matching_commands = all(row[k] == control[k] for k in (
            "old_end", "next_start", "next_end", "old_hash", "next_hash", "color_hash", "depth_hash"))
        eligible = (matching_device_entry and matching_stack and same_ai_control and matching_refresh and
                    matching_state and matching_commands and launch[0] <= launch[1])
        observed, baseline = timing(row), timing(control)
        signed = {name: diff(bounds, baseline[name])
                  for name, bounds in observed.items() if eligible and bounds and baseline[name]}
        output.append(dict(visit=row["visit"], mode=row["mode"], eligible=eligible,
                           exact_cut=projection(c, exact=True) == projection(d, exact=True),
                           matching_state=matching_state, matching_commands=matching_commands,
                           write_apertures={key: dict(zip(names, cut, strict=True))
                                            for key, cut in writes.items()},
                           write_intersections={key: [lo, hi] if lo <= hi else None
                                                for key, (lo, hi) in openings.items()},
                           **dict(zip(names, (observed, baseline), strict=True)),
                           **{f"signed_{names[0]}_minus_{names[1]}": signed}))
        if conflict["version"] == 5:
            output[-1]["cadence"] = dict(zip(names, (row["cadence"], control["cadence"]), strict=True))
    return dict(matching_device_entry=matching_device_entry,
                exact_device_entry=conflict["device_entry"] == disjoint["device_entry"],
                matching_stack=matching_stack,
                same_ai_control=same_ai_control, matching_refresh=matching_refresh, arms=output)


def compare_cache_layout(data, reference):
    profiles = {item["cache_layout"]["profile"]: item for item in (data, reference)}
    return compare_cache_pair(profiles["conflict"], profiles["disjoint"])


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--summary", action="store_true")
    cli.add_argument("--check", action="store_true", help="score historical version 1 packets")
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--cache-control", type=Path, help="pair with the reciprocal version 4 profile")
    cli.add_argument("--cadence-control", action="append", type=Path, default=[],
                     help="compare with a matching version 5 snapshot schedule")
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    if args.check and data["version"] != 1:
        cli.error("Use the ROM result row to score version 2 and later packets")
    errors = functional(data)
    report = dict(functional_issues=errors, summary=summary(data))
    if args.summary and "warmup" in data:
        report.update(setup=data["setup"], attempts=data["attempts"], device_entry=data["device_entry"],
                      warmup=data["warmup"])
    if args.reference and not errors:
        report["comparison"] = compare(data, [decode(r.read_bytes()) for r in args.reference])
    if args.cache_control:
        other = decode(args.cache_control.read_bytes())
        if (data["version"] != 4 or other["version"] != 4 or
                data["cache_layout"]["profile"] == other["cache_layout"]["profile"]):
            cli.error("Pair one conflict and one disjoint version 4 packet")
        report["cache_comparison"] = compare_cache_layout(data, other)
    if args.cadence_control:
        report["cadence_comparisons"] = {}
        for path in args.cadence_control:
            other = decode(path.read_bytes())
            if data["version"] != 5 or other["version"] != 5:
                cli.error("Cadence comparisons require two version 5 packets")
            names = data["cache_layout"]["profile"], other["cache_layout"]["profile"]
            if names[0] == names[1]:
                cli.error("Cadence comparison requires two different snapshot schedules")
            report["cadence_comparisons"][names[1]] = compare_cache_pair(data, other, names)
    if "cache_layout" in data:
        report["cache_layout"] = data["cache_layout"]
    if not args.summary:
        report["raw"] = data
    print(json.dumps(report, indent=2))
    comparison = report.get("comparison", ())
    if not args.check:
        return False
    if errors or any(not row["matched"] for row in comparison):
        return True
    for mode in MODES:
        visits = [row for row in comparison if row["mode"] == mode]
        metrics = {name for visit in visits for name in visit["timing_issues"]}
        for name in metrics:
            intervals = [visit["signed_count_differences"].get(name) for visit in visits]
            if any(interval is None for interval in intervals) or max(
                    sum(hi < 0 for _, hi in intervals), sum(lo > 0 for lo, _ in intervals)) > len(visits) // 2:
                return True
    return False


if __name__ == "__main__":
    raise SystemExit(main())
