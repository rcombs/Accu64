#!/usr/bin/env python3
"""Decode JSI1/JSI2 JR/SC exception frames and independently visited raw MI taps."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_nested_ip2 import age, overlap, signed
from scope_mailbox import decode as decode_mailbox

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
memory guard other_guard landed returned seed_sc final_status reserved
finish_lo finish_hi ack_lo ack_hi sp_status sp_pc final_mi final_cause ack_mi
""".split()
HEADER_STRUCT = Struct(f">{len(HEADER)}I")
ROW_STRUCT = Struct(f">{len(ROW)}I")
PAIRED_STATE = "seed_bd state_lo state_cause state_status state_epc state_hi frame_close".split()
PAIRED_ROW_STRUCT = Struct(f">{len(ROW) + len(PAIRED_STATE)}I")
PAIRED_SLOTS = (0, 16, 24, 28, 32, 36, 40, 44, 48, 56, 72, 136)
ARMS = ("tlbs", "tlbs_exl", "ades", "ades_exl", "mapped_clear", "mapped_reserved")
OBSERVERS = ("cause", "raw_pre", "raw_post")


def decode(raw):
    if raw.startswith(b"ASMB"):
        _, raw = decode_mailbox(raw)
    if len(raw) < HEADER_STRUCT.size:
        raise ValueError("Truncated JSI header")
    report = dict(zip(HEADER, HEADER_STRUCT.unpack_from(raw), strict=True))
    paired = report["magic"] == 0x4A534932
    keys, row_struct = (ROW + PAIRED_STATE, PAIRED_ROW_STRUCT) if paired else (ROW, ROW_STRUCT)
    layout = (0x4A534932, 2, row_struct.size, 4) if paired else (0x4A534931, 1, row_struct.size, 4)
    if tuple(report[k] for k in ("magic", "version", "stride", "step")) != layout:
        raise ValueError("Unknown JSI layout")
    if report["max_slots"] not in ((136,) if paired else (104, 136)):
        raise ValueError("Unknown JSI slots")
    schedule = PAIRED_SLOTS if paired else tuple(range(0, report["max_slots"] + 1, 4))
    sweep = len(schedule)
    phases = sweep + 2
    seeds = 2 if paired else 1
    num_fault = len(OBSERVERS) * seeds * phases * 4
    per_visit = num_fault + 2 * seeds
    if (report["count"] != 2 * per_visit or report["complete"] > report["count"] or
            len(raw) != HEADER_STRUCT.size + report["complete"] * row_struct.size):
        raise ValueError("Invalid JSI length")
    rows = []
    for ordinal, words in enumerate(row_struct.iter_unpack(raw[HEADER_STRUCT.size:])):
        r = dict(zip(keys, words, strict=True))
        visit, index = divmod(ordinal, per_visit)
        if visit:
            index = per_visit - 1 - index
        if index >= num_fault:
            seed, arm = divmod(index - num_fault, 2)
            observer, phase, arm = 0, sweep, 4 + arm
        else:
            group, member = divmod(index, phases * 4)
            observer, seed = divmod(group, seeds)
            phase, arm = divmod(member, 4)
        slots = schedule[phase] if phase < sweep else report["max_slots"]
        if (r["visit"], r["arm"], r["phase"], r["observer"], r["slots"], r["start_pc"], r.get("seed_bd", 0)) != (
                visit, arm, phase, observer, slots, report["rsp_break"] - 4 * slots, seed):
            raise ValueError(f"Unexpected JSI arm at row {ordinal + 1}")
        r.update(
            arm=ARMS[arm], observer=OBSERVERS[observer],
            mode="sweep" if phase < sweep else ("masked" if phase == sweep else "pending"),
            before_age=age(r["before_lo"], r["before_hi"], r),
            issue_age=age(r["issue"], r["issue"], r),
            after_age=age(r["after_lo"], r["after_hi"], r) if r["vector"] else None,
            vector_age=age(r["vector_count"], r["vector_count"], r) if r["vector"] else None,
            finish_age=age(r["finish_lo"], r["finish_hi"], r),
        )
        if paired:
            r.update(
                state_age=age(r["state_lo"], r["state_hi"], r),
                frame_age=age(r["vector_count"], r["frame_close"], r) if r["vector"] else None,
                observed_seed_bd=r["seed_cause"] >> 31,
                pre_bd=r["state_cause"] >> 31,
                fault_bd=r["cause"] >> 31 if r["vector"] else None,
                fault_epc_from_seed=signed(r["epc"], r["seed_epc"]) if r["vector"] else None,
            )
        rows.append(r)
    report.update(magic="JSI2" if paired else "JSI1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["arm"], r.get("seed_bd", 0), r["phase"], r["observer"]): r for r in report["rows"]}
    for r in report["rows"]:
        if r["observer"] != "cause" or not r["after_age"]:
            continue
        key = r["visit"], r["arm"], r.get("seed_bd", 0), r["phase"]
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
            "raw_post_visit_issue_age": post["issue_age"],
            **({"seed_bd": r["seed_bd"]} if "seed_bd" in r else {}),
            "release_residues": [rr["release_lo"] % 32 for rr in (r, pre, post)],
        }


def intersection(intervals):
    if not all(intervals):
        return None
    lo, hi = max(a[0] for a in intervals), min(a[1] for a in intervals)
    return [lo, hi] if lo <= hi else None


def paired_comparisons(pairs):
    index = {(r["visit"], r["arm"], r["mode"], r["slots"], r["seed_bd"]): r for r in pairs}
    for (visit, arm, mode, slots, seed), clear in index.items():
        if seed:
            continue
        set_bd = index.get((visit, arm, mode, slots, 1))
        if set_bd is None:
            continue
        early = intersection([row["overlap"][0] for row in (clear, set_bd)])
        late = intersection([row["overlap"][1] for row in (clear, set_bd)])
        issue = intersection([row[key] for row in (clear, set_bd)
                              for key in ("issue_age", "raw_post_visit_issue_age")])
        level = clear["cause"] if clear["cause"] == clear["mi"] == set_bd["cause"] == set_bd["mi"] else None
        yield dict(visit=visit, arm=arm, mode=mode, slots=slots, level=level,
                   cause=[clear["cause"], set_bd["cause"]], mi=[clear["mi"], set_bd["mi"]],
                   before_overlap=early, after_overlap=late, issue_overlap=issue)


def check(report):
    if report["flags"] or report["complete"] != report["count"]:
        raise ValueError(f"{report['magic']} completed {report['complete']}/{report['count']}, flags {report['flags']:#x}")


def check_transition(pairs):
    for visit in range(2):
        for arm in ARMS[:4]:
            for state in ("11", "01", "00"):
                if not any(p["visit"] == visit and p["arm"] == arm and p["mode"] == "sweep" and
                           p["cause"] == p["mi"] == state and all(p["overlap"]) for p in pairs):
                    raise ValueError(f"No matched {state} at {arm}, visit {visit + 1}")


def check_paired_transition(pairs):
    for visit in range(2):
        for arm in ARMS[:4]:
            states = {p["level"] for p in pairs if p["visit"] == visit and p["arm"] == arm
                      and p["mode"] == "sweep" and all(p[key] for key in
                      ("before_overlap", "after_overlap", "issue_overlap"))}
            if not {"00", "01", "11"} <= states:
                raise ValueError(f"Incomplete paired transitions at {arm}, visit {visit + 1}: {states}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require guest functional witnesses")
    parser.add_argument("--check-transition", action="store_true", help="also require overlapping edges in each fault arm")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    pairs = list(comparisons(report))
    paired = list(paired_comparisons(pairs)) if report["magic"] == "JSI2" else []
    if args.check or args.check_transition:
        check(report)
    if args.check_transition:
        if report["magic"] == "JSI2":
            check_paired_transition(paired)
        else:
            check_transition(pairs)
    print(json.dumps(report | {"comparisons": pairs, "paired_comparisons": paired}, indent=2))


if __name__ == "__main__":
    main()
