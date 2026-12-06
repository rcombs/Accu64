#!/usr/bin/env python3
"""Decode the RSP-issued DPC handoff across an opaque paint tail."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">20I")
TRIAL = struct.Struct(">166I")
VISITS = 4
MODES = ("live-wrap", "drained-wrap", "live-end-only")
EVENTS = ("old_fetch", "old_paint", "old_dp", "old_drained", "pre_release", "offered",
          "pending_both", "admission", "next_pixel", "raw_dp", "terminal")
SIZE = HEADER.size + VISITS * len(MODES) * TRIAL.size
OWNERS = ("before_offer", "after_start", "after_end")
FREEZE, CMD_BUSY, DMA_BUSY, END_VALID, START_VALID = 2, 0x40, 0x100, 0x200, 0x400
PENDING = START_VALID | END_VALID
BUSY = PENDING | CMD_BUSY | DMA_BUSY
MI_SP, MI_DP = 1, 0x20
GREY, RED, BLUE = 0x2223, 0xf801, 0x003f
HALT_BROKE, SIG1 = 3, 0x100
RETIRED_PC = 0x8c


def owner(words):
    return dict(zip(("start", "end", "current", "status"), words, strict=True))


def event(words):
    if not words[2]:
        return None
    return dict(aperture=[words[0], words[2]], read_count=list(words[1:3]), dp=owner(words[3:7]),
                sp=words[7], mi=words[8], pixels=list(words[9:12]))


def trial(words, mode):
    failed, old_end, next_start, next_end = words[:4]
    old_ack, sp_ack, dp_ack, pc, tag, color_errors, depth_guards, color_hash = words[10:18]
    rsp = {label: owner(words[i:i + 4]) for label, i in zip(OWNERS, (22, 26, 30), strict=True)}
    events = {label: event(words[i:i + 12])
              for label, i in zip(EVENTS, range(34, TRIAL.size // 4, 12), strict=True)}
    return dict(mode=mode, failed=failed, old_end=old_end, next_start=next_start, next_end=next_end,
                old_end_write=list(words[4:6]), release=list(words[6:8]), offer=list(words[8:10]),
                old_ack=old_ack, sp_ack=sp_ack, dp_ack=dp_ack, pc=pc, tag=tag,
                color_errors=color_errors, depth_guards=depth_guards, color_hash=color_hash,
                final_pixels=list(words[18:22]), rsp=rsp, events=events)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, failed, completed, attempted, tv, high, low, frame, depth,
     sp, dp, mi, ai, ai_len, pi, si, upper_words, successor_words) = HEADER.unpack_from(raw)
    if (magic, version, ready, upper_words, successor_words) != (0x52505431, 1, 1, 62, 46):
        raise ValueError("Invalid paint-tail packet header")
    visits = []
    offset = HEADER.size
    for _ in range(VISITS):
        rows = {}
        for mode in MODES:
            r = trial(TRIAL.unpack_from(raw, offset), mode)
            r["functional_issues"] = core_problems(r, high, low, upper_words)
            r["handoff_issues"] = handoff_problems(r, high)
            rows[mode] = r
            offset += TRIAL.size
        visits.append(rows)
    return dict(failed=failed, completed=completed, attempted=attempted, tv=tv, high=high,
                low=low, frame=frame, depth=depth, entry=dict(sp=sp, dp=dp, mi=mi,
                ai=ai, ai_len=ai_len, pi=pi, si=si), visits=visits)


def frame_hash():
    value = 2166136261
    for y in range(256):
        for x in range(320):
            old = 8 <= x < 312 and 8 <= y < 216
            next_marker = 24 <= x < 48 and 232 <= y < 240
            color = RED if old else BLUE if next_marker else GREY
            value = ((value ^ color) * 16777619) & 0xffffffff
    return value


FRAME_HASH = frame_hash()


def core_problems(row, high, low, upper_words):
    events = row["events"]
    mode = row["mode"]
    start = high if mode == "live-end-only" else low
    old_end = high + upper_words * 4 + (8 if mode == "drained-wrap" else 0)
    end = old_end + 184 if mode == "live-end-only" else low + 184
    if row["failed"] or not events["terminal"]:
        return ["incomplete"]
    errors = []
    if (row["old_end"], row["next_start"], row["next_end"]) != (
            old_end, old_end if mode == "live-end-only" else low, end):
        errors.append("offer addresses")
    if row["color_errors"] or row["depth_guards"] or row["color_hash"] != FRAME_HASH or (
            row["final_pixels"] != [RED, RED, BLUE, GREY]):
        errors.append("surfaces")
    terminal = events["terminal"]
    dp = terminal["dp"]
    if ((dp["start"], dp["end"], dp["current"]) != (start, end, end)
            or dp["status"] & (BUSY | FREEZE) or not terminal["mi"] & MI_DP or row["dp_ack"] & MI_DP):
        errors.append("terminal DP and ACK")
    if (row["pc"] != RETIRED_PC or row["tag"] != 0x752b
            or terminal["sp"] & HALT_BROKE != HALT_BROKE
            or not terminal["mi"] & MI_SP or row["sp_ack"] & MI_SP):
        errors.append("RSP offer, BREAK or ACK")
    if not all(events[name] for name in ("old_fetch", "pre_release", "offered", "admission",
                                         "old_paint", "next_pixel", "raw_dp")):
        errors.append("completion witnesses")
    if any(s["dp"]["status"] & FREEZE for s in events.values() if s) or any(
            s["status"] & FREEZE for s in row["rsp"].values()):
        errors.append("FREEZE was set")
    if mode == "drained-wrap":
        drained = events["old_drained"]
        if (not events["old_dp"] or not drained or row["old_ack"] & MI_DP
                or drained["dp"]["current"] != old_end or drained["dp"]["status"] & BUSY
                or drained["mi"] & MI_DP or drained["pixels"][1] != RED):
            errors.append("drained upper control")
    return errors


def handoff_problems(r, high):
    if r["functional_issues"]:
        return ["incomplete"]
    events = r["events"]
    mode = r["mode"]
    old_end, next_start, next_end = r["old_end"], r["next_start"], r["next_end"]
    linear = mode == "live-end-only"
    start = high if linear else next_start
    before, after_start, after_end = r["rsp"].values()
    problems = []
    if ((before["start"], before["end"], before["current"], before["status"] & PENDING)
            != (high, old_end, old_end, 0)
            or events["pre_release"]["dp"]["end"] != old_end
            or events["pre_release"]["dp"]["current"] != old_end
            or events["pre_release"]["mi"] & MI_DP):
        problems.append("upper fetch at release")
    if ((after_start["start"], after_start["end"], after_start["current"], after_start["status"] & PENDING)
            != (start, old_end, old_end, 0 if linear else START_VALID)):
        problems.append("START latch")
    if (after_end["start"] != start or after_end["end"] != next_end or
            not next_start <= after_end["current"] <= next_end or after_end["status"] & PENDING):
        problems.append("post-END ownership")

    offered, admitted, paint = (events[name] for name in ("offered", "admission", "old_paint"))
    if not offered["sp"] & SIG1:
        problems.append("offer signal")
    if mode == "drained-wrap":
        if offered["pixels"] != [RED, RED, GREY] or paint["aperture"][1] >= r["release"][0]:
            problems.append("old paint before drained offer")
    else:
        if (offered["pixels"] != [RED, GREY, GREY] or admitted["pixels"][1] != GREY
                or not before["status"] & CMD_BUSY):
            problems.append("old paint at live offer")
        if admitted["aperture"][1] >= paint["aperture"][0] or admitted["mi"] & MI_DP:
            problems.append("live admission before old paint")
        if paint["aperture"][1] >= events["next_pixel"]["aperture"][0]:
            problems.append("old and successor marker order")
    return problems


def signed(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]] if later and earlier else None


def pool(apertures):
    have = [pair for pair in apertures if pair is not None]
    return [min(pair[0] for pair in have), max(pair[1] for pair in have)] if have else None


def apertures(row):
    times = {label: sample["aperture"] if sample else None for label, sample in row["events"].items()}
    times["offer"] = row["offer"] if row["offer"][1] else None
    return times


def summarize(data):
    arms = {}
    for mode in MODES:
        rows = [visit[mode] for visit in data["visits"] if visit[mode]["old_end_write"][1]]
        if not rows:
            continue
        samples = [apertures(row) for row in rows]
        arms[mode] = dict(
            rows=len(rows), failures=[row["failed"] for row in rows],
            functional_issues=[row["functional_issues"] for row in rows],
            handoff_issues=[row["handoff_issues"] for row in rows],
            rsp=[row["rsp"] for row in rows],
            observed={label: sum(s[label] is not None for s in samples) for label in (*EVENTS, "offer")},
            from_old_end={label: pool(signed(s[label], r["old_end_write"]) for r, s in zip(rows, samples, strict=True))
                          for label in (*EVENTS, "offer")},
            from_offer={label: pool(signed(s[label], s["offer"]) for s in samples)
                        for label in ("old_paint", "admission", "next_pixel", "raw_dp")},
            admission_minus_paint=pool(signed(s["admission"], s["old_paint"]) for s in samples),
            post_offer_pixels=[r["events"]["offered"]["pixels"] if r["events"]["offered"] else None for r in rows],
            color_errors=[r["color_errors"] for r in rows], depth_guards=[r["depth_guards"] for r in rows],
            final_pixels=[r["final_pixels"] for r in rows], hashes=sorted({r["color_hash"] for r in rows}),
        )
    paired = {}
    for control in ("drained-wrap", "live-end-only"):
        signs = {}
        for label in ("admission", "raw_dp"):
            signs[label] = []
            for visit in data["visits"]:
                live, matched = (apertures(visit[mode]) for mode in ("live-wrap", control))
                signs[label].append(signed(signed(live[label], live["offer"]),
                                           signed(matched[label], matched["offer"])))
        paired[control] = signs
    return dict(failed=data["failed"], completed=data["completed"], attempted=data["attempted"],
                arms=arms, live_wrap_minus_control=paired)


def check(data, handoff):
    if (data["failed"] or data["completed"] != VISITS * len(MODES) or data["tv"] != 1
            or not 0 < data["low"] < data["high"] or (data["low"] | data["high"]) & 7):
        raise ValueError(f"Setup or completion flags {data['failed']:#x}, completed {data['completed']}")
    failures = []
    for number, visit in enumerate(data["visits"], 1):
        for mode, row in visit.items():
            issues = row["functional_issues"] + (row["handoff_issues"] if handoff else [])
            if issues:
                failures.append(f"Visit {number} {mode}: " + ", ".join(issues))
    if failures:
        raise ValueError("\n".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify completion, pixels and guards")
    parser.add_argument("--check-handoff", action="store_true", help="verify the hardware-qualified ordering")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_handoff:
            check(data, args.check_handoff)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
