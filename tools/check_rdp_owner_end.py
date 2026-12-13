#!/usr/bin/env python3
"""Decode #1163 lower START, END extensions and predecessor ownership."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">8I")
ROW = Struct(">223I")
ROWS = 12
ARMS = ("staged", "single", "retired")
PAINT_ARMS = ("terminal-paint", "queued-extensions", "queued-single")
STAGES = ("short", "extend", "payload", "fullsync")
OFFSETS = (40, 64, 88, 96)
MI_DP = 0x20
BACKGROUND = 0x11231123
PAINT = (0x913f913f, 0x07ff07ff, 0xffc1ffc1)


def interval(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def span(count):
    return 0 <= count[0] <= count[1] < 2_000_000


def both_clear(sample):
    return not (sample["mi_before"] | sample["mi_after"]) & MI_DP


def pending(sample):
    return not both_clear(sample)


def decode_row(words):
    cursor = iter(words)

    def get(n):
        return [next(cursor) for _ in range(n)]

    def named(names):
        return dict(zip(names.split(), get(len(names.split())), strict=True))

    def sample():
        return dict(count=get(2), **named("mi_before start end current status mi_after"))

    def write():
        return dict(count=get(2), **named("mi_before mi_after"))

    run = named("sequence visit arm failed epoch old_start old_end next_start next_end vi_control horizontal "
                "vertical beam old_commands next_commands pre_old")
    run["old_offers"] = [get(2) for _ in range(9)]
    for edge in ("old_fetched", "old_dp", "new_dp", "pre_sync"):
        run[edge] = get(2)
    for name in ("old_state", "new_state", "after_old_ack", "after_new_ack"):
        run[name] = sample()
    run["old_ack"], run["new_ack"] = write(), write()
    stages = {}
    for i, name in enumerate(STAGES):
        target, = get(1)
        stage = dict(target=target, write=write(), before=sample(), after=sample(), last=sample(), fetched=get(2))
        if stage["write"]["count"][1]:
            stage["before_old_dp"] = bool(run["pre_old"] & (1 << i))
            stage["offer_relative_to_old_dp"] = interval(stage["write"]["count"], run["old_dp"]) if run["old_dp"][1] else None
            if stage["fetched"][1]:
                stage["offer_to_current"] = interval(stage["fetched"], stage["write"]["count"])
        stages[name] = stage
    run["stages"] = stages
    run["before_sync"] = get(3)
    run["markers"] = get(6)
    run.update(named("marker_hash bad_pixels old_color old_depth"))
    run["guards"] = get(4)
    if run["old_dp"][1] and run["new_dp"][1]:
        run["old_to_final_dp"] = interval(run["new_dp"], run["old_dp"])
    return run


def current_owner(run, sample):
    current = sample["current"]
    if not sample["count"][1]:
        return "unobserved"
    if run["old_start"] <= current < run["old_end"]:
        return "predecessor"
    if current == run["old_end"]:
        return "predecessor-terminal"
    if run["next_start"] <= current <= run["next_end"]:
        return "successor"
    return "other"


def add_ownership(run):
    for name, stage in run["stages"].items():
        if not stage["write"]["count"][1]:
            continue
        write = stage["write"]
        stage["current_before"] = current_owner(run, stage["before"])
        stage["current_after"] = current_owner(run, stage["after"])
        if name == "fullsync":
            stage["old_dp_at_write"] = "acknowledged"
        elif write["mi_before"] & MI_DP:
            stage["old_dp_at_write"] = "already-asserted"
        elif write["mi_after"] & MI_DP:
            stage["old_dp_at_write"] = "straddled"
        else:
            stage["old_dp_at_write"] = "clear"


def validate(run, index, errors, paint=False):
    visit, arm = divmod(index, 3)

    arms = PAINT_ARMS if paint else ARMS

    def check(valid, label):
        if not valid:
            errors.append(f"{visit}/{arms[arm]}: {label}")

    expected_seq = 3 * visit + (3 - arm if visit & 1 else arm + 1)
    check((run["visit"], run["arm"], run["sequence"]) == (visit, arm, expected_seq), "reciprocal visit order")
    if run["failed"]:
        errors.append(f"{visit}/{arms[arm]}: guest flags {run['failed']:#x}")
        return
    start, old, end = run["next_start"], run["old_end"], run["next_end"]
    check(run["old_start"] - start == 0x800 and old - run["old_start"] == 7536 and end - start == 96,
          "lower successor range")
    check((run["vi_control"], run["horizontal"], run["beam"] & 0x3fe) ==
          (0x13016, 0x006c02ec if visit >= 2 else 0, 192), "video setup and launch beam")
    for i, bounds in enumerate(run["old_offers"]):
        target = 2048 + i * 8192
        check(span(bounds) and target <= bounds[0] <= target + 128, f"old offer {i}")
    edges = ("old_dp", "new_dp", "pre_sync")
    if not paint or arm == 0:
        edges += ("old_fetched",)
    check(all(span(run[n]) and run[n][1] for n in edges), "fetch, DP and marker apertures")
    previous = old
    for i, name in enumerate(STAGES):
        s = run["stages"][name]
        if (arm != 1 if paint else arm == 1) and i < 2:
            check(not s["target"] and not s["write"]["count"][1], f"{name}: single-offer control")
            continue
        write, before, after = s["write"], s["before"], s["after"]
        check(s["target"] == start + OFFSETS[i], f"{name}: target")
        if paint and i < 3:
            owner = s["current_before"]
            if arm == 0:
                check(owner == "predecessor-terminal" and before["status"] & 0x20, f"{name}: old pipe still busy")
            else:
                check(owner == s["current_after"] == "predecessor", f"{name}: predecessor still owns CURRENT")
            check(s["old_dp_at_write"] == "clear" and not pending(before), f"{name}: raw old DP")
            check(not before["status"] & 2 and not after["status"] & 2 and
                  (i == 0 or arm != 1 or before["start"] == start), f"{name}: unchanged START")
            if name == "payload":
                check(s["fetched"][1] and span(s["fetched"]) and s["fetched"][1] <= run["old_ack"]["count"][0],
                      "last payload fetched before old ACK and FullSync")
        else:
            check(before["current"] == previous and before["end"] == previous and
                  (previous == old or before["start"] == start), f"{name}: predecessor cursor")
            check(after["start"] == start and after["end"] == s["target"] and not after["status"] & 2,
                  f"{name}: accepted START/END")
            check(s["fetched"][1] and span(s["fetched"]) and s["last"]["current"] == s["target"],
                  f"{name}: reached CURRENT")
        check(all(span(b) for b in (before["count"], write["count"], after["count"], s["last"]["count"])) and
              before["count"][1] <= write["count"][0] <= write["count"][1] <= after["count"][0],
              f"{name}: offer/read bracket sequence")
        confirmed = (i < 3 and both_clear(before) and both_clear(write)
                     and not (run["old_dp"][1] and run["old_dp"][1] <= write["count"][0]))
        check(confirmed == s["before_old_dp"], f"{name}: classification of the old raw edge")
        previous = s["target"]
    if paint:
        check(run["pre_old"] == (7 if arm == 1 else 4), "payload offers before the old raw edge")
    else:
        check(not run["pre_old"] & ~7 and (arm != 2 or run["pre_old"] == 0), "already-retired control")
    for irq, stage in (("old", "payload"), ("new", "fullsync")):
        w, state = run[f"{irq}_ack"], run[f"after_{irq}_ack"]
        target = run["stages"][stage]["target"]
        check(span(w["count"]) and run[f"{irq}_dp"][1] <= w["count"][0] and pending(run[f"{irq}_state"]) and
              w["mi_before"] & MI_DP and not w["mi_after"] & MI_DP and both_clear(state) and
              state["current"] == state["end"] == target, f"{irq}: independent raw DP and ACK")
    check(run["old_ack"]["count"][1] <= run["stages"]["fullsync"]["write"]["count"][0],
          "old ACK precedes the terminal FullSync")
    check(run["markers"] == [value for value in PAINT for _ in range(2)] and not run["bad_pixels"] and
          (run["old_color"], run["old_depth"]) == (0x438d4965, 0x16f0eec5) and
          run["guards"] == [BACKGROUND, BACKGROUND, 0x716d9bc3, 0x716d9bc3], "final draw and guards")


def decode(raw):
    if len(raw) != HEADER.size + ROWS * ROW.size:
        raise ValueError("Invalid ownership packet length")
    magic, version, rows, complete, flags, stride, sample_pc, write_pc = HEADER.unpack_from(raw)
    paint = magic == 0x52534532
    if magic not in (0x52534531, 0x52534532) or (version, rows, stride) != (1, ROWS, ROW.size) or complete > rows:
        raise ValueError("Invalid ownership header")
    errors, runs, outputs = [], [], {}
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        run = decode_row(words)
        if not run["sequence"]:
            continue
        if paint:
            add_ownership(run)
        validate(run, i, errors, paint)
        if not run["failed"]:
            observed = tuple(run[k] for k in ("old_commands", "next_commands", "old_color", "old_depth", "marker_hash"))
            if outputs.setdefault(run["visit"], observed) != observed:
                errors.append(f"{run['visit']}: command or output drift")
        runs.append(run)
    if complete > len(runs):
        errors.append("Completion count")
    return dict(sha256=sha256(raw).hexdigest(), rows=rows, complete=complete, flags=flags,
                sample_pc=sample_pc, write_pc=write_pc, errors=errors, runs=runs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing scope")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    print(json.dumps(result, indent=2))
    return bool(args.check and (result["flags"] or result["errors"] or result["complete"] != ROWS))


if __name__ == "__main__":
    raise SystemExit(main())
