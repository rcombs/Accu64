#!/usr/bin/env python3
"""Decode NBI1 nested-branch exception frames and independent raw MI visits."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER_FIELDS = """
magic version count complete flags stride code fault badvaddr vector tap_first tap_second
rsp_break step max_slots seed seed_return status_before status_after epc_before epc_after
mask_before mask_after vector_command_before vector_slot_before vector_command_after
vector_slot_after vi_control vi_horizontal vi_vertical
""".split()
ROW_FIELDS = """
visit treatment observer slots start_pc flags initial_mi mask release_lo release_hi
prior_cause prior_epc witness guard returned reserved
""".split()
FRAME_FIELDS = "vector lo value hi cause epc badvaddr status marker".split()
TAIL_FIELDS = """
seed_count seed_cause seed_epc seed_badvaddr finish_lo finish_hi ack_lo ack_hi
final_status final_pc final_mi final_cause ack_mi
""".split()
OBSERVERS = ("cause", "mi_first", "mi_second")
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS) + 2 * len(FRAME_FIELDS) + len(TAIL_FIELDS)}I")


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def age(lo, hi, row):
    return [signed(lo, row["release_hi"]), signed(hi, row["release_lo"])]


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated NBI1 header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (report["magic"], report["version"], report["stride"], report["step"], report["max_slots"]) != (
            0x4E424931, 1, ROW.size, 4, 256):
        raise ValueError("Unknown NBI1 layout")
    sweep = report["max_slots"] // report["step"] + 1
    treatments = sweep + 2
    visits = treatments * len(OBSERVERS)
    if (report["count"] != 2 * visits or report["complete"] > report["count"] or
            len(raw) != HEADER.size + ROW.size * report["complete"]):
        raise ValueError("NBI1 length does not match the number of completed visits")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words[:len(ROW_FIELDS)], strict=True))
        visit, slot = divmod(index, visits)
        if visit:
            slot = visits - 1 - slot
        observer, treatment = divmod(slot, treatments)
        if tuple(row[k] for k in ("visit", "observer", "treatment")) != (visit, observer, treatment):
            raise ValueError(f"Unexpected NBI1 visit order at row {index}")
        offset = len(ROW_FIELDS)
        frames = []
        for i in range(2):
            frame = dict(zip(FRAME_FIELDS, words[offset:offset + len(FRAME_FIELDS)], strict=True))
            offset += len(FRAME_FIELDS)
            frame["age"] = age(frame["lo"], frame["hi"], row)
            frame["vector_age"] = age(frame["vector"], frame["vector"], row)
            frame["observer"] = "mi" if observer == i + 1 else "cause"
            frame["level"] = int(bool(frame["value"] & (1 if frame["observer"] == "mi" else 0x400)))
            frames.append(frame)
        row.update(zip(TAIL_FIELDS, words[offset:], strict=True))
        row["mode"] = "sweep" if treatment < sweep else ("masked" if treatment == sweep else "pending")
        row["observer"] = OBSERVERS[observer]
        row["frames"] = frames
        row["finish_age"] = age(row["finish_lo"], row["finish_hi"], row)
        row["ack_age"] = age(row["ack_lo"], row["ack_hi"], row)
        rows.append(row)
    report.update(magic="NBI1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["treatment"], r["observer"]): r for r in report["rows"]}
    for cause in report["rows"]:
        if cause["observer"] != "cause":
            continue
        key = cause["visit"], cause["treatment"]
        raw = [rows.get((*key, observer)) for observer in OBSERVERS[1:]]
        if any(row is None for row in raw):
            continue
        cause_frames = cause["frames"]
        raw_frames = [row["frames"][i] for i, row in enumerate(raw)]
        common = [overlap(c["age"], m["age"]) for c, m in zip(cause_frames, raw_frames, strict=True)]
        raw_pair = "".join(str(f["level"]) for f in raw_frames)
        yield {
            "visit": cause["visit"], "slots": cause["slots"], "mode": cause["mode"],
            "cause": "".join(str(f["level"]) for f in cause_frames), "mi": raw_pair,
            "cause_age": [f["age"] for f in cause_frames], "mi_age": [f["age"] for f in raw_frames],
            "overlap": common, "release_residues": [r["release_lo"] % 32 for r in (cause, *raw)],
            "split_edge_bounds": [raw_frames[0]["age"][0], raw_frames[1]["age"][1]]
            if raw_pair == "01" and all(interval is not None for interval in common) else None,
        }


def check(report):
    if report["flags"] or report["complete"] != report["count"]:
        flags = Counter(f"{r['flags']:#x}" for r in report["rows"] if r["flags"])
        raise ValueError(f"NBI1 complete {report['complete']}/{report['count']}, "
                         f"flags {report['flags']:#x}, row flags {dict(flags)}")
    if (report["code"], report["vi_control"], report["vi_horizontal"], report["vi_vertical"]) != (
            0x801A8000, 0, 0, 0x03FF0000):
        raise ValueError("Unexpected NBI1 scratch or quiet VI setup")


def check_transition(pairs):
    for visit in range(2):
        for level in ("11", "01", "00"):
            if not any(p["visit"] == visit and p["mode"] == "sweep" and p["cause"] == p["mi"] == level
                       and all(interval is not None for interval in p["overlap"]) for p in pairs):
                raise ValueError(f"No overlapping raw MI and Cause {level} cohort in visit {visit}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest functional checks")
    parser.add_argument("--check-transition", action="store_true", help="require overlapping before, between and after cohorts")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    pairs = list(comparisons(report))
    if args.check or args.check_transition:
        check(report)
    if args.check_transition:
        check_transition(pairs)
    report["comparisons"] = pairs
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
