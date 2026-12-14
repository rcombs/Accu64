#!/usr/bin/env python3
"""Decode the #1362 beam copy, first store and first-access apertures."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_admission import intersection, relative
    from .check_cache_victim_short import HEADER, MAGIC
    from .check_cache_victim_walk import VI_NAMES, count_delta, edge, sound
else:
    from check_cache_victim_admission import intersection, relative
    from check_cache_victim_short import HEADER, MAGIC
    from check_cache_victim_walk import VI_NAMES, count_delta, edge, sound

ROW = struct.Struct(">37I")
STORE_ROW = struct.Struct(">47I")
FIRST_CALIBRATION = struct.Struct(">10I")
FIRST_ROW = struct.Struct(">45I")
PREDECESSORS = ("vi", "cause", "same-near", "other-near", "same-aged", "other-aged")
FIRST_ARMS = tuple(product((3008, 3120), ("cold", "resident"), ("lw", "sw"), PREDECESSORS))
FIRST_ROWS = 2 * len(FIRST_ARMS)
GATE_ROW = struct.Struct(">63I")
VERTICAL_WINDOWS = ("closed", "passing")
GATE_ARMS = tuple(product(("enabled", "paused"), (2928, 2952, 2976, 3000, 3024),
                          ("lw", "sw"), ("cause", "same", "other")))
GATE_ROWS = 4 * len(GATE_ARMS)
FIRST_DEVICES = ("sp", "dp", "pi", "si")
STORE_ARMS = tuple(product(("idle", "active"), (0, 8), ("cold", "resident"),
                           ("none", "first", "group")))
MODES = ("sham", "words", "memcpy")
ARMS = tuple(product((0, 4), ("cold", "resident"), ("uncached", "cold", "resident"), MODES))
ROWS = 2 * len(ARMS)
STORE_ROWS = 2 * len(STORE_ARMS)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete beam-copy packet")
    magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors, *vi = HEADER.unpack_from(raw)
    if (magic, ready) != (MAGIC, 1) or version not in (9, 10, 11, 12, 13, 14, 15):
        raise ValueError("Unexpected beam-copy packet header")
    report = dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, failed=failed,
                  tv=tv, code=code, pcm=pcm, scan=scan, pcm_errors=pcm_errors,
                  vi=dict(zip(VI_NAMES, vi, strict=True)))
    if version == 12:
        payload = HEADER.size + 4 * FIRST_CALIBRATION.size
        if len(raw) != payload + GATE_ROWS * GATE_ROW.size or completed > GATE_ROWS:
            raise ValueError("Unexpected beam gate packet size")
        report["calibration"] = [decode_calibration(cal)
                                 for cal in FIRST_CALIBRATION.iter_unpack(raw[HEADER.size:payload])]
        report["rows"] = decode_gates(raw[payload:], report["calibration"])
    elif version == 11:
        payload = HEADER.size + FIRST_CALIBRATION.size
        if len(raw) != payload + FIRST_ROWS * FIRST_ROW.size or completed > FIRST_ROWS:
            raise ValueError("Unexpected beam first-access packet size")
        cal = FIRST_CALIBRATION.unpack_from(raw, HEADER.size)
        report["calibration"] = decode_calibration(cal)
        report["rows"] = decode_first(raw[payload:], report["calibration"]["period"])
    else:
        stores = version in (10, 14, 15)
        total, layout = (STORE_ROWS, STORE_ROW) if stores else (ROWS, ROW)
        if len(raw) != HEADER.size + total * layout.size or completed > total:
            raise ValueError("Unexpected beam-copy packet size")
        report["rows"] = (decode_stores(raw[HEADER.size:], delayed=version == 15) if stores
                          else decode_copies(raw[HEADER.size:], paced=version == 13))
    return report


def decode_calibration(words):
    return dict(begin=edge(words[:4]), end=edge(words[4:8]), period=list(words[8:10]))


def first_access(w):
    launch = edge(w[8:12])
    pre, demand, end = list(w[12:14]), list(w[15:17]), list(w[18:20])
    durations = dict(pre=count_delta(pre[1], pre[0]), demand=count_delta(demand[1], demand[0]),
                     pre_to_demand=count_delta(demand[0], pre[1]),
                     end=count_delta(end[1], end[0]))
    return dict(address=w[0], predecessor_address=w[1], planned_phase=w[2], lead=w[3],
                timeout=w[4], write_value=w[5], tags=list(w[6:8]), launch=launch,
                pre=pre, pre_value=w[14], demand=demand, value=w[17], end=end,
                end_vi=w[20], opening=sound(w[21:28]), closing=sound(w[28:35]),
                devices_before=dict(zip(FIRST_DEVICES, w[35:39], strict=True)),
                devices_after=dict(zip(FIRST_DEVICES, w[39:43], strict=True)),
                errors=w[43], failed=w[44], durations=durations)


def projected_age(stamp, anchor, period):
    lo, hi = relative(stamp, anchor)
    return [lo - period[1], hi - period[0]]


def decode_first(raw, period):
    rows = []
    for i, w in enumerate(FIRST_ROW.iter_unpack(raw)):
        if not any(w):
            continue
        visit, arm = divmod(i, len(FIRST_ARMS))
        phase, source_state, access, predecessor = FIRST_ARMS[arm]
        row = first_access(w)
        row.update(visit=visit, arm=arm, phase=phase, source_state=source_state, access=access,
                   predecessor=predecessor,
                   issue_phase=projected_age(row["demand"][0], row["launch"]["count"], period))
        rows.append(row)
    return rows


def gate_ages(stamp, launch, next_edge, period):
    if not launch["current"] or not next_edge["current"]:
        return None
    prior = projected_age(stamp, launch["count"], period)
    lo, hi = relative(stamp, next_edge["count"])
    after = [lo + period[0], hi + period[1]]
    return dict(from_prior=prior, from_next=after, overlap=intersection([prior, after]))


def decode_gates(raw, calibrations):
    rows = []
    for i, w in enumerate(GATE_ROW.iter_unpack(raw)):
        if not w[62]:
            continue
        cohort, arm = divmod(i, len(GATE_ARMS))
        visit, vertical = divmod(cohort, len(VERTICAL_WINDOWS))
        refresh, phase, access, predecessor = GATE_ARMS[arm]
        next_edge = edge(w[49:53])
        period = calibrations[cohort]["period"]
        row = first_access(w)
        timings = dict(pre_issue=row["pre"][0], pre_return=row["pre"][1],
                       demand_issue=row["demand"][0], demand_return=row["demand"][1])
        ages = {key: gate_ages(stamp, row["launch"], next_edge, period)
                for key, stamp in timings.items()}
        row.update(visit=visit, arm=vertical * len(GATE_ARMS) + arm, sequence=w[62],
                   vertical=VERTICAL_WINDOWS[vertical], refresh=refresh, phase=phase, access=access,
                   predecessor=predecessor, entry=edge(w[45:49]), next_edge=next_edge,
                   gate=list(w[53:55]), ri=dict(zip(("before", "during", "leave", "after"), w[55:59])),
                   H_START=w[59], V_START=w[60], VI_CONTROL=w[61], ages=ages)
        rows.append(row)
    return rows


def gate_match(rows, field):
    bounds = [r["ages"][field]["overlap"] if r["ages"][field] else None for r in rows]
    if any(bound is None for bound in bounds) or any(r["failed"] for r in rows):
        return None
    return intersection(bounds)


GATE_KEYS = ("visit", "vertical", "refresh", "phase", "access", "predecessor")


def compare_gate(a, b):
    return dict(arms=[a["arm"], b["arm"]],
                keys=[[r[k] for k in GATE_KEYS] for r in (a, b)],
                pre_issue=gate_match((a, b), "pre_issue"),
                demand_issue=gate_match((a, b), "demand_issue"),
                failed=[a["failed"], b["failed"]],
                signed={k: v - b["durations"][k] for k, v in a["durations"].items()})


def gate_controls(rows):
    lookup = {tuple(row[k] for k in GATE_KEYS): row for row in rows}
    controls = {}
    pairs = (("passing_minus_closed", 1, "passing", "closed"),
             ("enabled_minus_paused", 2, "enabled", "paused"),
             ("same_minus_other", 5, "same", "other"))
    for name, axis, left, right in pairs:
        controls[name] = []
        for key, row in lookup.items():
            if key[axis] == left and (control := lookup.get(key[:axis] + (right,) + key[axis + 1:])):
                controls[name].append(compare_gate(row, control))
    four_way = []
    for (visit, vertical, refresh, phase, access, pre), row in lookup.items():
        if (vertical, refresh) != ("passing", "enabled"):
            continue
        a = lookup.get((visit, "passing", "paused", phase, access, pre))
        b = lookup.get((visit, "closed", "enabled", phase, access, pre))
        c = lookup.get((visit, "closed", "paused", phase, access, pre))
        if a and b and c:
            group = (row, a, b, c)
            four_way.append(dict(visit=visit, phase=phase, access=access, predecessor=pre,
                                 arms=[r["arm"] for r in group],
                                 pre_issue=gate_match(group, "pre_issue"),
                                 demand_issue=gate_match(group, "demand_issue"),
                                 signed={k: v - a["durations"][k] - b["durations"][k] + c["durations"][k]
                                         for k, v in row["durations"].items()}))
    controls["refresh_by_vertical"] = four_way
    return controls


def compare_first(a, b):
    phase = intersection([a["issue_phase"], b["issue_phase"]])
    same_beam = (a["end_vi"] & 0x3fe) == (b["end_vi"] & 0x3fe) == 104
    failed = [a["failed"], b["failed"]]
    return dict(visits=[a["visit"], b["visit"]], arms=[a["arm"], b["arm"]],
                levels=[[r["phase"], r["source_state"], r["access"], r["predecessor"]] for r in (a, b)],
                issue_phase=phase, matched=phase is not None and same_beam and not any(failed),
                failed=failed, signed={k: v - b["durations"][k] for k, v in a["durations"].items()})


def first_controls(rows):
    keys = ("visit", "phase", "source_state", "access", "predecessor")
    lookup = {tuple(row[k] for k in keys): row for row in rows}
    pairs = (
        ("cold_minus_resident", 2, "cold", "resident"),
        ("sw_minus_lw", 3, "sw", "lw"),
        ("vi_minus_cause", 4, "vi", "cause"),
        ("near_same_minus_other", 4, "same-near", "other-near"),
        ("aged_same_minus_other", 4, "same-aged", "other-aged"),
        ("same_near_minus_aged", 4, "same-near", "same-aged"),
        ("other_near_minus_aged", 4, "other-near", "other-aged"),
    )
    controls = {}
    for name, axis, left, right in pairs:
        signs = []
        for key, row in lookup.items():
            if key[axis] != left:
                continue
            other = lookup.get(key[:axis] + (right,) + key[axis + 1:])
            if other is not None:
                signs.append(compare_first(row, other))
        controls[name] = signs
    return controls


def decode_copies(raw, paced=False):
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw)):
        visit, arm = divmod(i, len(ARMS))
        align, source_state, dest_state, mode = ARMS[arm]
        launch, anchor = edge(w[6:10]), edge(w[20:24])
        copy, return_call, submit = list(w[14:16]), list(w[16:18]), list(w[18:20])
        opening = sound(w[24:31])
        at_edge = launch["count"]
        spans = dict(beam=count_delta(at_edge[1], at_edge[0]), stage=count_delta(copy[0], at_edge[1]),
                     copy=count_delta(copy[1], copy[0]), callee_tail=count_delta(return_call[0], copy[1]),
                     caller_return=count_delta(return_call[1], return_call[0]),
                     caller_setup=count_delta(submit[0], return_call[1]), submit=count_delta(submit[1], submit[0]),
                     before_submit=count_delta(submit[0], at_edge[1]))
        rows.append(dict(visit=visit, arm=arm, alignment=align, source_state=source_state, dest_state=dest_state,
                         mode="paced" if paced and mode == "memcpy" else mode,
                         source=w[0], dest=w[1], kernel=w[2], tags=list(w[10:14]),
                         launch=launch, copy=copy, return_call=return_call, submit=submit, anchor=anchor,
                         opening=opening, devices=list(w[31:35]), errors=w[35], failed=w[36], durations=spans,
                         copy_phase=relative(copy[0], at_edge), submit_phase=relative(submit[0], at_edge),
                         pcm_age=relative(anchor["count"][1], submit)))
        rows[-1]["paced_kernel" if paced else "library"] = w[3]
    return rows


def decode_stores(raw, delayed=False):
    rows = []
    for i, w in enumerate(STORE_ROW.iter_unpack(raw)):
        visit, arm = divmod(i, len(STORE_ARMS))
        audio, source_offset, source_state, tap = STORE_ARMS[arm]
        launch, audio_edge = edge(w[6:10]), edge(w[21:25])
        copy, return_call, offer = list(w[14:16]), list(w[16:18]), list(w[25:27])
        opening = w[18] if delayed else launch["count"][1]
        before, after = sound(w[27:34]), sound(w[34:41])
        spans = dict(stage=count_delta(copy[0], opening), copy=count_delta(copy[1], copy[0]),
                     caller_return=count_delta(return_call[1], return_call[0]),
                     beam=count_delta(launch["count"][1], launch["count"][0]),
                     offer=count_delta(offer[1], offer[0]))
        if delayed:
            spans["launch_delay"] = count_delta(opening, launch["count"][1])
        if tap != "none":
            spans["store_cut"] = count_delta(w[20], opening)
            spans["cut_to_copy"] = count_delta(copy[0], w[20])
        rows.append(dict(visit=visit, arm=arm, audio=audio, source_offset=source_offset,
                         source_state=source_state, tap=tap, source=w[0], dest=w[1], kernel=w[2],
                         tags=list(w[10:14]), launch=launch, copy=copy, return_call=return_call,
                         stamp=w[20], audio_edge=audio_edge, offer=offer, before=before, after=after,
                         devices=list(w[41:45]), errors=w[45], failed=w[46], durations=spans,
                         launch_phase=relative(opening, audio_edge["count"]),
                         offer_age=relative(opening, offer)))
        if delayed:
            rows[-1]["store_opening"] = opening
    return rows


def compare_stores(a, b):
    beam = intersection([a["launch_phase"], b["launch_phase"]])
    same_audio = a["audio"] == b["audio"]
    lengths = [[r["before"]["length"], r["after"]["length"]] for r in (a, b)]
    durations = a["durations"].keys() & b["durations"].keys()
    return dict(visits=[a["visit"], b["visit"]], arms=[a["arm"], b["arm"]],
                launch_phase=beam, offer_age=intersection([a["offer_age"], b["offer_age"]]),
                ai_lengths=lengths, same_audio=same_audio, failed=[a["failed"], b["failed"]],
                signed={name: a["durations"][name] - b["durations"][name] for name in sorted(durations)})


def store_controls(rows):
    key = ("visit", "audio", "source_offset", "source_state", "tap")
    lookup = {tuple(row[k] for k in key): row for row in rows}
    controls = {name: [] for name in ("cold_minus_resident", "split_minus_same", "active_minus_idle",
                                     "first_minus_unstamped", "group_minus_unstamped", "group_minus_first")}
    for (visit, audio, offset, state, tap), row in lookup.items():
        if state == "cold":
            controls["cold_minus_resident"].append(compare_stores(
                row, lookup[visit, audio, offset, "resident", tap]))
        if offset:
            controls["split_minus_same"].append(compare_stores(
                row, lookup[visit, audio, 0, state, tap]))
        if audio == "active":
            controls["active_minus_idle"].append(compare_stores(
                row, lookup[visit, "idle", offset, state, tap]))
        if tap != "none":
            controls[f"{tap}_minus_unstamped"].append(compare_stores(
                row, lookup[visit, audio, offset, state, "none"]))
        if tap == "group":
            controls["group_minus_first"].append(compare_stores(
                row, lookup[visit, audio, offset, state, "first"]))
    return controls


def compare(a, b):
    return dict(visit=a["visit"], arms=[a["arm"], b["arm"]], modes=[a["mode"], b["mode"]],
                copy_phase=intersection([a["copy_phase"], b["copy_phase"]]),
                submit_phase=intersection([a["submit_phase"], b["submit_phase"]]),
                pcm_age=intersection([a["pcm_age"], b["pcm_age"]]),
                ai_lengths=[a["opening"]["length"], b["opening"]["length"]],
                failed=[a["failed"], b["failed"]],
                signed={name: value - b["durations"][name] for name, value in a["durations"].items()})


def paired(rows):
    result = []
    for sham, words, paced in zip(rows[::3], rows[1::3], rows[2::3], strict=True):
        result.extend((compare(words, sham), compare(paced, sham), compare(paced, words)))
    return result


def placement_controls(rows):
    lookup = {(row["visit"], row["alignment"], row["source_state"], row["dest_state"], row["mode"]): row
              for row in rows}
    source, destination, alignment = [], [], []
    for key, row in lookup.items():
        visit, offset, src, dst, mode = key
        if src == "cold":
            source.append(compare(row, lookup[visit, offset, "resident", dst, mode]))
        if dst == "cold":
            destination.append(compare(row, lookup[visit, offset, src, "resident", mode]))
        if offset == 4:
            alignment.append(compare(row, lookup[visit, 0, src, dst, mode]))
    return dict(cold_minus_resident_source=source, cold_minus_resident_dest=destination,
                shifted_minus_aligned_dest=alignment)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    p.add_argument("--json", type=Path)
    args = p.parse_args()
    report = decode(args.packet.read_bytes())
    version = report["version"]
    if version == 12:
        rows, comparator = GATE_ROWS, compare_gate
        report["gate_controls"] = gate_controls(report["rows"])
    elif version == 11:
        rows, comparator = FIRST_ROWS, compare_first
        report["first_controls"] = first_controls(report["rows"])
    elif version in (10, 14, 15):
        rows, comparator = STORE_ROWS, compare_stores
        report["store_controls"] = store_controls(report["rows"])
    else:
        rows, comparator = ROWS, compare
        report["pairs"] = paired(report["rows"])
        report["placement_controls"] = placement_controls(report["rows"])
    report["references"] = {}
    for path in args.reference:
        reference = decode(path.read_bytes())
        if reference["version"] != report["version"]:
            p.error("comparison packets must use the same version")
        lookup = {(r["visit"], r["arm"]): r for r in reference["rows"]}
        distances = [comparator(r, lookup[key]) for r in report["rows"]
                     if (key := (r["visit"], r["arm"])) in lookup]
        report["references"][reference["sha256"]] = distances
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{rows} arms, ROM failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != rows)


if __name__ == "__main__":
    raise SystemExit(main())
