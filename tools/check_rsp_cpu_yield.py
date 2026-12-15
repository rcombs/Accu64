#!/usr/bin/env python3
"""Decode YTK1 CPU SIG0 offers and task-kind controls."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER_FIELDS = """
magic version count completed flags stride cpu_entry offer_pc release_pc write_pc tap_pc pre_pc
rsp_entry poll_pc break_pc list end vi_control vi_h vi_v vi_current mi_mask cpu_status
""".split()
ROW_FIELDS = """
visit background age observer kind flags target anchor offer_lo offer_hi release_lo release_hi
issue_lo issue_hi tap_lo tap_hi sample last_clear anchor_next pre_lo pre_hi pre_value status_before mi_before cause_before dram_before
len_before current_before dpc_before ri_before status pc result work guard kind_after dram len mi
cause current dpc_status ri_after settle_lo settle_hi early_status early_mi early_cause settled_count
ack cause_ack final_current final_status final_mi
""".split()
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS)}I")
OBSERVERS = ("status", "mi", "cause", "current", "pre_result")
KINDS = ("zero", "graphics", "audio")
AGES = (0, 64, 112, 160, 208, 248, 272, 288, 320, 416)
MASKS = (0, 1, 0x400, 0, 0)
NORMAL = 0x4E4F524D
YIELDED = 0x5949454C
ARMS = 2 * len(AGES) * len(OBSERVERS) * len(KINDS)


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def relative(r, edge):
    return [signed(r[f"{edge}_lo"], r["release_hi"]), signed(r[f"{edge}_hi"], r["release_lo"])]


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated YTK1 header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["count"], report["stride"]) != (0x59544B31, 1, 2 * ARMS, ROW.size)
            or report["completed"] > 2 * ARMS or len(raw) != HEADER.size + report["completed"] * ROW.size):
        raise ValueError("Unexpected YTK1 layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, ARMS)
        if visit:
            slot = ARMS - slot - 1
        slot, kind = divmod(slot, len(KINDS))
        slot, observer = divmod(slot, len(OBSERVERS))
        background, age = divmod(slot, len(AGES))
        if words[:5] != (visit, background, AGES[age], observer, kind):
            raise ValueError(f"Unexpected YTK1 visit order at row {index}")
        r = dict(zip(ROW_FIELDS, words, strict=True))
        r.update(sequence=index + 1, observer_name=OBSERVERS[observer], kind_name=KINDS[kind],
                 background_name="mapped" if background else "idle",
                 exit={NORMAL: "normal", YIELDED: "yield"}.get(r["result"], "unsettled"))
        if r["release_hi"]:
            r["release_after_target"] = [signed(r[f"release_{cut}"], r["target"]) for cut in ("lo", "hi")]
            r["release_count_residue"] = r["release_lo"] % 3
            r["peer_to_release"] = [signed(r["release_lo"], r["offer_hi"]), signed(r["release_hi"], r["offer_lo"])]
            r["write_after_release"] = relative(r, "issue")
            r["pre_after_release"] = relative(r, "pre")
            r["tap_after_release"] = relative(r, "tap")
            r["settle_after_release"] = relative(r, "settle")
            if MASKS[observer]:
                if r["sample"] & MASKS[observer]:
                    r["irq_after_release"] = [
                        signed(r["last_clear"], r["release_hi"]) if r["last_clear"] else None,
                        r["tap_after_release"][1],
                    ]
                else:
                    r["irq_clear_through"] = r["tap_after_release"][0]
        rows.append(r)
    report.update(magic="YTK1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    rows = {(r["visit"], r["background"], r["age"], r["observer"], r["kind"]): r
            for r in report["rows"] if "write_after_release" in r}
    pairs = []
    for (visit, background, age, observer, kind), r in rows.items():
        if not kind or not (control := rows.get((visit, background, age, observer, 0))):
            continue
        irq, baseline = r.get("irq_after_release"), control.get("irq_after_release")
        pair = dict(visit=visit, background=r["background_name"], age=age, observer=r["observer_name"],
                    kind=r["kind_name"], control=control["kind_name"],
                    release_overlap=overlap(r["release_after_target"], control["release_after_target"]),
                    peer_overlap=overlap(r["peer_to_release"], control["peer_to_release"]),
                    issue_overlap=overlap(r["write_after_release"], control["write_after_release"]),
                    pre_overlap=overlap(r["pre_after_release"], control["pre_after_release"]),
                    count_residues=[control["release_count_residue"], r["release_count_residue"]],
                    work_delta=r["work"] - control["work"], exits=[control["exit"], r["exit"]])
        if observer == 4:
            pair["pre_values"] = [control["pre_value"], r["pre_value"]]
        if irq and baseline:
            pair["signed_irq_delta"] = [None if irq[0] is None else irq[0] - baseline[1],
                                        None if baseline[0] is None else irq[1] - baseline[0]]
        pairs.append(pair)
    return pairs


def check(report):
    if report["flags"] or report["completed"] != report["count"]:
        errors = [(r["sequence"], hex(r["flags"])) for r in report["rows"] if r["flags"]]
        raise ValueError(f"YTK1 completed {report['completed']}/{report['count']}, "
                         f"flags {report['flags']:#x}, affected visits {errors[:24]}")
    if (report["cpu_entry"], report["rsp_entry"], report["vi_control"] & 3, report["vi_h"], report["vi_v"],
            report["vi_current"], report["mi_mask"], report["cpu_status"] & 1,
            report["end"] - report["list"]) != (0x80216000, 0x100, 0, 0, 0x03FF0000, 0, 1, 0, 0x3FC0):
        raise ValueError("Unexpected YTK1 placement or quiet state")
    for r in report["rows"]:
        expected = 0x43 | (0x80 if r["age"] else 0)
        if ((r["status"] & 0xff, r["pc"], r["guard"], r["kind_after"]) !=
                (expected, report["break_pc"] + 4, 0xC19ACBE7, r["kind"])
                or (r["dram"], r["len"]) != (r["dram_before"], r["len_before"])
                or not r["mi"] & 1 or not r["cause"] & 0x400 or r["ack"] & 1 or r["cause_ack"] & 0x400
                or r["final_current"] != (report["end"] if r["background"] else r["current_before"])
                or bool(r["final_mi"] & 0x20) != bool(r["background"])
                or (r["observer_name"] == "pre_result" and
                    (signed(r["issue_lo"], r["pre_hi"]) < 0 or r["pre_value"] not in (0x69784219, NORMAL)))
                or r["exit"] == "unsettled" or (r["exit"] == "normal" and r["work"] != 288)
                or (r["exit"] == "yield" and (not r["age"] or not 24 <= r["work"] <= 288 or r["work"] % 24))):
            raise ValueError(f"YTK1 functional mismatch at visit {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="require the guest's functional witnesses")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    if args.check:
        check(report)
    report["comparisons"] = comparisons(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
