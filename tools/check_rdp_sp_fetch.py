#!/usr/bin/env python3
"""Decode the matched-END SP DMA fetch and draw control (Accu64 ID 1157)."""

import argparse
import json
from pathlib import Path
import re

if __package__:
    from .check_text import batches
else:
    from check_text import batches

ID = 1157
RUNS = 5
LEARNED = 4
OFFSETS = (1544, 2320, 3064, 3808, 4552, 5296, 6040, 6784, 7536)
MI_DP = 0x20
ROW_ROUNDS = 8192
VISIBLE_FINAL_LEAD = 256
KINDS = ("draw", "nop")
EVENTS = ("end_to_current", "end_to_dp", "current_to_dp")
# Rounded allowances around the independently qualified NTSC launch pairs.
# Keep the command-only delay, draw delay, and post-fetch tail independent.
TIMING_BANDS = (
    {"draw": ((140000, 155000), (150000, 167000), (8500, 12000)),
     "nop": ((250, 650), (250, 650), (-250, 250))},
    {"draw": ((205000, 235000), (220000, 249000), (12000, 18000)),
     "nop": ((425, 875), (425, 850), (-250, 250))},
)
OPENING_BANDS = (((-800, -550), (-1050, -800)), ((-850, -450), (-1250, -950)))

FIELDS = {
    "": (2, "arm count failed from end sp vi ai_len ai_status backlogged ack fetched_lo fetched_hi dp_lo dp_hi",
         "ddxxxxxdxdxdddd"),
    "ENV": (1, "source origin horizontal beam_start beam_dp release_lo release_hi command_hash pc raw_sp ack_sp rd_len wr_len",
            "xxxxxddxxxxxx"),
    "OFFER": (2, "target end lo hi", "dxdd"),
    "SAMPLE": (3, "lo hi end current status mi", "ddxxxx"),
    "AP": (2, "lo hi", "dd"),
    "OPEN": (2, "lo cursor_hi hi end current status mi", "dddxxxx"),
    "SP": (2, "lo hi remaining status mem dram_before dram_after", "dddxxxx"),
    "PIXELS": (1, "color_hash depth_hash color_a color_b depth_a depth_b color_guard depth_guard", "xxxxxxxx"),
    "CURSOR": (3, "before after", "dd"),
    "DELTA": (2, "fetch_lo fetch_hi dp_lo dp_hi tail_lo tail_hi", "dddddd"),
    "LAST": (3, "source horizontal beam_start beam_dp target write_lo write_hi end after_end "
                "before_current after_current cursor_lo cursor_hi after_status after_mi failed",
             "xxxxdddxxxxddxxx"),
    "COMPLETE": (3, "count fetched_lo fetched_hi dp_lo dp_hi current status mi failed", "dddddxxxx"),
    "RETRY": (2, "target end_lo end_hi before_lo before_hi before_current after_lo after_hi after_current",
              "dddddxddx"),
}


def interval(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def bracket(row, lo="lo", hi="hi"):
    return [row[lo], row[hi]]


def parse(text, generation, *, test_id=ID, prefix="RDPDMAFETCH"):
    line_pattern = re.compile(r"ACCU64/1 " + re.escape(prefix) + r"([A-Z]*) (.+)")
    groups = dict(batches(text))
    if generation is None:
        generation = next(reversed(groups))
    if generation not in groups or test_id not in groups[generation]:
        raise ValueError("Missing the requested generation or test")
    rec = {kind: {} for kind in FIELDS}
    begin = text.split(f"ACCU64/1 BEGIN {generation} ", 1)[1]
    for line in begin.split(f"ACCU64/1 END {generation}\n", 1)[0].splitlines():
        hit = line_pattern.fullmatch(line)
        if not hit:
            continue
        kind, body = hit.groups()
        keys, fields, types = FIELDS[kind]
        words = body.split()
        key = tuple(int(word) for word in words[:keys])
        data = dict(zip(fields.split(),
                        (int(w, 16 if t == "x" else 10)
                         for w, t in zip(words[keys:], types, strict=True)), strict=True))
        if key in rec[kind]:
            raise ValueError(f"Duplicate record {kind} {key}")
        rec[kind][key] = data
    return generation, groups[generation][test_id], rec


def row(rec, index, *, test_id=ID):
    r = rec[""][test_id, index]
    env = rec["ENV"][index,]
    offers = [dict(rec["OFFER"][index, k],
                   before=rec["SAMPLE"][index, k, 0], after=rec["SAMPLE"][index, k, 1],
                   cursor_count=bracket(rec["AP"][index, k])) for k in range(r["count"])]
    fetched = bracket(r, "fetched_lo", "fetched_hi")
    dp = bracket(r, "dp_lo", "dp_hi")
    final = bracket(offers[-1])
    return dict(r, **env, offers=offers, terminal=rec["SAMPLE"].get((index, r["count"], 2)),
                sp_progress=[rec["SP"][index, k] for k in range(5)], pixels=rec["PIXELS"][index,],
                opening=[rec["OPEN"][index, k] for k in range(2)],
                end_to_current=interval(fetched, final), end_to_dp=interval(dp, final),
                current_to_dp=interval(dp, fetched))


def compare(active, idle):
    cursors = [dict(before=a["before"]["current"] - b["before"]["current"],
                    after=a["after"]["current"] - b["after"]["current"],
                    read_count=interval(a["cursor_count"], b["cursor_count"]),
                    end_count=interval(bracket(a), bracket(b)))
               for a, b in zip(active["offers"], idle["offers"], strict=True)]
    opening = [
        dict(bytes=a["current"] - b["current"],
             active_from_first_end=interval(bracket(a, "lo", "cursor_hi"), bracket(active["offers"][0])),
             idle_from_first_end=interval(bracket(b, "lo", "cursor_hi"), bracket(idle["offers"][0])))
        for a, b in zip(active["opening"], idle["opening"], strict=True)]
    return dict(cursor=cursors, opening=opening,
                **{key: interval(active[key], idle[key]) for key in EVENTS})


def inspect_run(run, arm, schedule, visible, *, late_released=None, depth_update=True):
    want_nop = arm in (2, 3)
    expected_hashes = (0x9e4901c5 if want_nop else 0x438d4965,
                       0x16f0eec5 if depth_update and not want_nop else 0x80a09dc5)
    pixels = run["pixels"]
    if (run["arm"], run["count"], run["failed"]) != (arm, len(OFFSETS), 0):
        raise ValueError(f"Arm {arm} incomplete, flags {run['failed']:#x}")
    if (pixels["color_hash"], pixels["depth_hash"]) != expected_hashes or (
            pixels["color_guard"], pixels["depth_guard"]) != (0x716d9bc3, 0x716d9bc3):
        raise ValueError(f"Arm {arm} output")
    if ((run["source"] & 2047) > 2048 - 320 or run["horizontal"] != (0x006c02ec if visible else 0)
            or run["beam_start"] & 0x3fe != 192 or run["vi"] != 0x13016
            or run["ai_len"] or run["ai_status"] & 0x80000000):
        raise ValueError(f"Arm {arm} phase or devices")
    if run["end"] - run["from"] != OFFSETS[-1] or not (run["terminal"]["mi"] & MI_DP) or run["ack"] & MI_DP:
        raise ValueError(f"Arm {arm} final range or DP ACK")
    if not all(0 <= lo <= hi for lo, hi in ((run["fetched_lo"], run["fetched_hi"]),
                                           (run["dp_lo"], run["dp_hi"]))) or not (
            run["fetched_hi"] and run["dp_hi"]):
        raise ValueError(f"Arm {arm} missing terminal edge")

    previous = run["from"]
    slack = 256 if arm == LEARNED else 128
    for i, (o, offset, target) in enumerate(zip(run["offers"], OFFSETS, schedule, strict=True)):
        if (o["target"] != target or not target <= o["lo"] <= target + slack
                or o["lo"] > o["hi"] or o["end"] != run["from"] + offset):
            raise ValueError(f"Arm {arm} offer {i} schedule or range")
        before, after = o["before"], o["after"]
        lo, hi = o["cursor_count"]
        if (not o["hi"] <= lo == after["lo"] <= hi <= after["hi"] or
                not previous <= after["current"] <= o["end"] or after["end"] != o["end"] or
                after["current"] & 7 or before["mi"] & MI_DP or
                (i < len(OFFSETS) - 1 and after["mi"] & MI_DP)):
            raise ValueError(f"Arm {arm} offer {i} aperture or fetch")
        previous = after["current"]

    first = run["offers"][0]
    previous = first["after"]["current"]
    for i, s in enumerate(run["opening"], 1):
        if (not first["lo"] + 256 * i <= s["lo"] <= s["cursor_hi"] <= s["hi"] <= run["offers"][1]["lo"]
                or not previous <= s["current"] <= first["end"] or s["end"] != first["end"]
                or s["current"] & 7 or s["mi"] & MI_DP or s["status"] & 2):
            raise ValueError(f"Arm {arm} opening burst aperture {i}")
        previous = s["current"]

    samples = run["sp_progress"]
    progress = [p["remaining"] for p in samples]
    released = not arm & 1 if late_released is None else late_released
    if late_released is not None and (progress[:3] != [ROW_ROUNDS] * 3 or
                                      any(p["status"] & 15 != 1 for p in samples[:3])):
        raise ValueError(f"Arm {arm} SP moved before terminal CURRENT")
    if not released:
        if progress != [ROW_ROUNDS] * 5 or run["raw_sp"] & 1:
            raise ValueError(f"Arm {arm} idle SP moved")
    else:
        if late_released is None:
            if not ROW_ROUNDS >= progress[0] > progress[1] > progress[2] >= progress[3] > progress[4] == 0:
                raise ValueError(f"Arm {arm} active SP progress")
        elif not ROW_ROUNDS >= progress[3] >= progress[4] == 0:
            raise ValueError(f"Arm {arm} late SP drain")
        if not run["raw_sp"] & 1 or (run["rd_len"], run["wr_len"]) != (0xff8, 0xff8):
            raise ValueError(f"Arm {arm} SP terminal state")
    if run["ack_sp"] & 1:
        raise ValueError(f"Arm {arm} SP ACK")


def attach_fetch_diagnostics(records, cohorts):
    """Cross-check the extra final-offer and completion records when present."""
    if not (records["LAST"] or records["COMPLETE"]):
        return
    expected = {(ID, visit, arm) for visit in range(len(cohorts)) for arm in range(RUNS)}
    if records["LAST"].keys() != expected or records["COMPLETE"].keys() != expected:
        raise ValueError("Incomplete final-offer or completion diagnostics")
    for visit, cohort in enumerate(cohorts):
        for arm, run in enumerate(cohort["runs"]):
            key = (ID, visit, arm)
            last, complete = records["LAST"][key], records["COMPLETE"][key]
            offer = run["offers"][-1]
            after = offer["after"]
            envelope = ("source", "horizontal", "beam_start", "beam_dp", "failed")
            if (any(last[k] != run[k] for k in envelope)
                    or (last["target"], last["end"], last["after_end"]) != (offer["target"], offer["end"], after["end"])
                    or bracket(last, "write_lo", "write_hi") != bracket(offer)
                    or bracket(last, "cursor_lo", "cursor_hi") != offer["cursor_count"]
                    or (last["before_current"], last["after_current"]) != (offer["before"]["current"], after["current"])
                    or (last["after_status"], last["after_mi"]) != (after["status"], after["mi"])):
                raise ValueError(f"Visit {visit} arm {arm} final offer diagnostics disagree")
            if (any(complete[k] != run[k] for k in ("count", "fetched_lo", "fetched_hi", "dp_lo", "dp_hi", "failed"))
                    or any(complete[k] != run["terminal"][k] for k in ("current", "status", "mi"))):
                raise ValueError(f"Visit {visit} arm {arm} completion diagnostics disagree")
            run["last_trace"] = last
            run["complete_trace"] = complete


def fetch_video_profile(text, generation):
    begin = text.split(f"ACCU64/1 BEGIN {generation} ", 1)[1]
    report = begin.split(f"ACCU64/1 END {generation}\n", 1)[0]
    rows = [line.split()[2:] for line in report.splitlines() if line.startswith("ACCU64/1 FETCHVI ")]
    if not rows:
        return None
    if len(rows) != 1 or len(rows[0]) != 2:
        raise ValueError("Invalid FETCHVI record")
    total, lead = map(int, rows[0])
    if total not in (3032, 3093, 3155) or lead not in (128, 256, 384):
        raise ValueError("Unknown FETCHVI sampling profile")
    return {"horizontal_total": total, "visible_final_lead": lead}


def decode(text, generation=None):
    generation, result, records = parse(text, generation)
    video = fetch_video_profile(text, generation)
    _, _, retry_records = parse(text, generation, prefix="RDPFETCHRETRY")
    retry_visits = {index // 2 for _, index in retry_records[""]}
    if retry_records[""].keys() != {(ID, i * 2 + arm) for i in retry_visits for arm in range(2)}:
        raise ValueError("Incomplete final cursor retry pair")
    if not retry_visits <= {2, 3}:
        raise ValueError("Final cursor retry outside the visible visits")
    cohorts = []
    for i in range(4):
        visible = i >= 2
        runs = [row(records, RUNS * i + a) for a in range(RUNS)]
        schedule = [o["lo"] for o in runs[LEARNED]["offers"]]
        nominal = [2048 + 8192 * k for k in range(len(OFFSETS))]
        if visible:
            if video:
                nominal[-1] -= video["visible_final_lead"]
            elif runs[LEARNED]["offers"][-1]["target"] == nominal[-1] - VISIBLE_FINAL_LEAD:
                nominal[-1] -= VISIBLE_FINAL_LEAD
        inspect_run(runs[LEARNED], LEARNED, nominal, visible)
        for a, run in enumerate(runs[:LEARNED]):
            inspect_run(run, a, schedule, visible)
        for address in ("from", "end", "source", "origin", "horizontal"):
            if len({r[address] for r in runs}) != 1:
                raise ValueError(f"Cohort {i} placement changed")
        hashes = [r["command_hash"] for r in runs]
        if not hashes[0] == hashes[1] == hashes[4] or hashes[2] != hashes[3] or hashes[0] == hashes[2]:
            raise ValueError(f"Cohort {i} command hashes")
        paired = {name: compare(runs[2 * w], runs[2 * w + 1]) for w, name in enumerate(KINDS)}
        for w, name in enumerate(KINDS):
            d = paired[name]
            if d["cursor"] != [dict(records["CURSOR"][i, w, k], read_count=c["read_count"],
                                    end_count=c["end_count"]) for k, c in enumerate(d["cursor"])]:
                raise ValueError(f"Cohort {i} {name} signed cursor")
            logged = records["DELTA"][i, w]
            if [d[key] for key in EVENTS] != [bracket(logged, f"{k}_lo", f"{k}_hi")
                                            for k in ("fetch", "dp", "tail")]:
                raise ValueError(f"Cohort {i} {name} signed timing")
        contrast = {key: interval(paired["draw"][key], paired["nop"][key]) for key in EVENTS}
        first_draw_pair = [records["RETRY"][i, arm] for arm in range(2) if (i, arm) in records["RETRY"]]
        cohort = dict(visible=visible, reverse=bool(i & 1), runs=runs,
                      active_minus_idle=paired, draw_minus_nop_contrast=contrast, first_draw_pair=first_draw_pair)
        if i in retry_visits:
            if any(retry_records[""][ID, i * 2 + arm]["count"] != len(OFFSETS) for arm in range(2)):
                raise ValueError(f"Cohort {i} final cursor retry did not complete")
            pair = [row(retry_records, i * 2 + arm) for arm in range(2)]
            for arm, run in enumerate(pair):
                inspect_run(run, arm, schedule, visible)
                for key in ("from", "end", "source", "origin", "horizontal", "command_hash"):
                    if run[key] != runs[LEARNED][key]:
                        raise ValueError(f"Cohort {i} retry arm {arm} changed {key}")
            cohort["retry"] = dict(runs=pair, active_minus_idle=compare(*pair))
        cohorts.append(cohort)
    attach_fetch_diagnostics(records, cohorts)
    if result[0] not in ("MATCH", "DIFFERENT", "TIMING_MATCH"):
        raise ValueError(f"Unexpected guest row {ID}: {result[0]}")
    replay = dict(generation=generation, rom_result=result, cohorts=cohorts)
    if video:
        replay["video"] = video
    return replay


def pair_timing_issues(i, name, pair, visible):
    failures = []
    for k, (mark, (lo, hi)) in enumerate(zip(pair["opening"], OPENING_BANDS[visible], strict=True)):
        if not lo <= mark["bytes"] <= hi:
            failures.append(f"Visit {i} {name} opening {k}: {mark['bytes']} bytes outside {lo} to {hi}")
    for key, bounds in zip(EVENTS, TIMING_BANDS[visible][name], strict=True):
        lo, hi = pair[key]
        if not bounds[0] <= lo <= hi <= bounds[1]:
            failures.append(f"Visit {i} {name} {key}: [{lo}, {hi}] outside {bounds}")
    return failures


def final_cursor_overlap(runs):
    left, right = (interval(offer["cursor_count"], bracket(offer)) for offer in
                   (r["offers"][-1] for r in runs[:2]))
    return max(left[0], right[0]) <= min(left[1], right[1])


def final_cursor_edge(runs):
    active, idle = (run["offers"][-1] for run in runs[:2])
    prior = runs[0]["offers"][-2]["after"]["current"]
    idle_current = idle["after"]["current"]
    return (final_cursor_overlap(runs)
            and prior - idle_current == -1648
            and prior <= active["before"]["current"] <= active["after"]["current"]
            and active["after"]["current"] - prior == 160
            and idle_current - idle["before"]["current"] in (0, 80, 160))


def timing_issues(cohorts):
    failures = []
    for i, c in enumerate(cohorts):
        visible = c["visible"]
        for name, pair in c["active_minus_idle"].items():
            failures.extend(pair_timing_issues(i, name, pair, visible))
        want = -1648 if visible else -1488
        draw = c["active_minus_idle"]["draw"]["cursor"][-1]["after"]
        in_band = want - 128 <= draw <= want + 128
        # Older captures may retain a second pair for diagnostics.
        # The original final cursor is always authoritative.
        if not in_band:
            failures.append(f"Visit {i} final draw cursor: {draw} bytes outside {want - 128} to {want + 128}")
        for r in c["runs"][2:4]:
            if not r["from"] < r["opening"][0]["current"] < r["offers"][0]["end"]:
                failures.append(f"Visit {i} NOP arm {r['arm']}: first delayed CURRENT did not sample a partial fetch")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--generation", type=int)
    parser.add_argument("--check-timing", action="store_true", help="verify the signed hardware timing bands")
    args = parser.parse_args()
    try:
        result = decode(args.transcript.read_text(), args.generation)
        result["timing_issues"] = timing_issues(result["cohorts"])
        if args.check_timing and result["timing_issues"]:
            raise ValueError("\n".join(result["timing_issues"]))
    except (KeyError, OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    kind, values, _ = result["rom_result"]
    return kind != "MATCH" and not (kind == "TIMING_MATCH" and values[-1] == 0)


if __name__ == "__main__":
    raise SystemExit(main())
