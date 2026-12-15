#!/usr/bin/env python3
"""Decode JSI1 JR/SC exception frames and independently visited raw MI taps."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_nested_ip2 import age, overlap

HEADER = """
magic version count complete flags stride code branch seed mapped unmapped seed_hi
pre post rsp_break step max_slots status status_after epc epc_after mask mask_after
index index_after refill_before refill_slot_before extended_before extended_slot_before
general_before general_slot_before refill_after refill_slot_after extended_after
extended_slot_after general_after general_slot_after vi_control vi_horizontal vi_vertical
hi_upper hi context_upper context xcontext_upper xcontext
hi_after_upper hi_after context_after_upper context_after xcontext_after_upper xcontext_after
""".split()
ROW = """
visit arm phase observer slots start_pc initial_mi flags
release_lo release_hi before_lo before_value before_hi issue pre_status pre_hi pre_epc
seed_count seed_cause seed_epc seed_hi
vector_count after_lo after_value after_hi cause epc badvaddr fault_status entry_hi result vector
memory guard other_guard landed returned cleared final_status reserved
finish_lo finish_hi ack_lo ack_hi sp_status sp_pc final_mi final_cause ack_mi
""".split()
HEADER_STRUCT = Struct(f">{len(HEADER)}I")
ROW_STRUCT = Struct(f">{len(ROW)}I")
ARMS = ("tlbs", "tlbs_exl", "ades", "ades_exl", "mapped_clear", "mapped_reserved")
OBSERVERS = ("cause", "raw_pre", "raw_post")


def decode(raw):
    if len(raw) < HEADER_STRUCT.size:
        raise ValueError("Truncated JSI1 header")
    report = dict(zip(HEADER, HEADER_STRUCT.unpack_from(raw), strict=True))
    if tuple(report[k] for k in ("magic", "version", "stride", "step")) != (
            0x4A534931, 1, ROW_STRUCT.size, 4):
        raise ValueError("Unknown JSI1 layout")
    if report["max_slots"] not in (104, 136):
        raise ValueError("Unknown JSI1 layout")
    sweep = report["max_slots"] // report["step"] + 1
    phases = sweep + 2
    num_fault = len(OBSERVERS) * phases * 4
    per_visit = num_fault + 2
    if (report["count"] != 2 * per_visit or report["complete"] > report["count"] or
            len(raw) != HEADER_STRUCT.size + report["complete"] * ROW_STRUCT.size):
        raise ValueError("Invalid JSI1 length")
    rows = []
    for index, words in enumerate(ROW_STRUCT.iter_unpack(raw[HEADER_STRUCT.size:])):
        r = dict(zip(ROW, words, strict=True))
        visit, index = divmod(index, per_visit)
        if visit:
            index = per_visit - 1 - index
        if index >= num_fault:
            observer, phase, arm = 0, sweep, 4 + index - num_fault
        else:
            observer, group = divmod(index, phases * 4)
            phase, arm = divmod(group, 4)
        slots = phase * report["step"] if phase < sweep else report["max_slots"]
        if (r["visit"], r["arm"], r["phase"], r["observer"], r["slots"], r["start_pc"]) != (
                visit, arm, phase, observer, slots, report["rsp_break"] - 4 * slots):
            raise ValueError(f"Unexpected JSI1 arm at row {len(rows) + 1}")
        r.update(
            arm=ARMS[arm], observer=OBSERVERS[observer],
            mode="sweep" if phase < sweep else ("masked" if phase == sweep else "pending"),
            before_age=age(r["before_lo"], r["before_hi"], r),
            issue_age=age(r["issue"], r["issue"], r),
            after_age=age(r["after_lo"], r["after_hi"], r) if r["vector"] else None,
            vector_age=age(r["vector_count"], r["vector_count"], r) if r["vector"] else None,
            finish_age=age(r["finish_lo"], r["finish_hi"], r),
        )
        rows.append(r)
    report.update(magic="JSI1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["arm"], r["phase"], r["observer"]): r for r in report["rows"]}
    for r in report["rows"]:
        if r["observer"] != "cause" or not r["after_age"]:
            continue
        key = r["visit"], r["arm"], r["phase"]
        pre, post = rows.get((*key, "raw_pre")), rows.get((*key, "raw_post"))
        if pre is None or post is None or not post["after_age"]:
            continue
        common = [overlap(r["before_age"], pre["before_age"]),
                  overlap(r["after_age"], post["after_age"])]
        yield {
            "visit": r["visit"], "arm": r["arm"], "mode": r["mode"], "slots": r["slots"],
            "cause": f"{bool(r['before_value'] & 0x400):d}{bool(r['after_value'] & 0x400):d}",
            "mi": f"{bool(pre['before_value'] & 1):d}{bool(post['after_value'] & 1):d}",
            "cause_age": [r["before_age"], r["after_age"]],
            "mi_age": [pre["before_age"], post["after_age"]],
            "overlap": common,
            "issue_age": r["issue_age"],
            "raw_pre_visit_issue_age": pre["issue_age"],
            "release_residues": [rr["release_lo"] % 32 for rr in (r, pre, post)],
        }


def check(report):
    if report["flags"] or report["complete"] != report["count"]:
        raise ValueError(f"JSI1 completed {report['complete']}/{report['count']}, flags {report['flags']:#x}")


def check_transition(pairs):
    for visit in range(2):
        for arm in ARMS[:4]:
            for state in ("11", "01", "00"):
                if not any(p["visit"] == visit and p["arm"] == arm and p["mode"] == "sweep" and
                           p["cause"] == p["mi"] == state and all(p["overlap"]) for p in pairs):
                    raise ValueError(f"No matched {state} at {arm}, visit {visit + 1}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require guest functional witnesses")
    parser.add_argument("--check-transition", action="store_true", help="also require overlapping edges in each fault arm")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    pairs = list(comparisons(report))
    if args.check or args.check_transition:
        check(report)
    if args.check_transition:
        check_transition(pairs)
    print(json.dumps(report | {"comparisons": pairs}, indent=2))


if __name__ == "__main__":
    main()
