#!/usr/bin/env python3
"""Decode equal-END thaw apertures and matched PipeSync/NOP contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">12I")
FIELDS = """
sequence visit arm treatment observer age errors initial_lo initial_hi before_current before_status
start_reg end_reg value read_reg tap_age poll pixel start_value start_lo start_hi offer_lo offer_hi
frozen_lo frozen_current frozen_status frozen_end frozen_mi frozen_pixel frozen_hi
release_lo release_hi read_lo read_hi read_value negative_lo negative_value
settled_start settled_end settled_current settled_status settled_mi settled_sp
ack resumed_current resumed_mi resumed_ack resumed_first resumed_last
recovery_current recovery_status recovery_mi recovery_ack
first_pixel last_pixel guard_errors command_hash
""".split()
ROW = Struct(f">{len(FIELDS)}I")
OBSERVERS = ("current", "status", "end", "raw_dp", "first_color", "last_color", "dp_edge")
CUTS = tuple((age, kind) for age in (32, 64, 96, 192) for kind in range(4)) + (
    (32, 4), (64, 4), (96, 4), (192, 4), (1536, 4), (1792, 4), (1920, 4),
    (1792, 5), (1920, 5), (32, 6),
)
TREATMENTS = ("sham", "end_only", "queued")
ARMS = 2 * len(TREATMENTS) * len(CUTS)
LATE_CUTS = ((32, 0), (192, 0)) + tuple((age, kind) for age in (648, 672, 704, 736, 800)
                                        for kind in (0, 1, 3)) + ((648, 6),)
LATE_PATHS = ((1, 0, "held_pipe"), (1, 2, "queued_pipe"), (4, 2, "queued_nop"))
LATE_ARMS = len(LATE_PATHS) * len(LATE_CUTS)
MAGICS = {0x54455131: "TEQ1", 0x54455132: "TEQ2"}


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(lo, hi, base_lo, base_hi):
    return [signed(lo, base_hi), signed(hi, base_lo)]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated equal-END thaw header")
    keys = "magic version count completed errors stride from end surface pc vi_control vi_h_start".split()
    report = dict(zip(keys, HEADER.unpack_from(raw), strict=True))
    profile = MAGICS.get(report["magic"])
    late = profile == "TEQ2"
    arms, cuts = (LATE_ARMS, LATE_CUTS) if late else (ARMS, CUTS)
    if (profile is None or (report["version"], report["count"], report["stride"]) != (1, 2 * arms, ROW.size)
            or report["completed"] > report["count"] or len(raw) != HEADER.size + 2 * arms * ROW.size):
        raise ValueError("Invalid equal-END thaw packet layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, arms)
        seq = visit * arms + (arms - slot if visit else slot + 1)
        if not words[0]:
            if any(words) or seq <= report["completed"]:
                raise ValueError(f"{profile} missing visit {seq}")
            continue
        block, tap = divmod(slot, len(cuts))
        age, observer = cuts[tap]
        if late:
            arm, treatment, path = LATE_PATHS[block]
        else:
            arm, treatment = 1 + block // len(TREATMENTS), block % len(TREATMENTS)
        if words[:6] != (seq, visit, arm, treatment, observer, age) or seq > report["completed"]:
            raise ValueError(f"{profile} schedule at visit {seq}")
        r = dict(zip(FIELDS, words, strict=True))
        r["observer_name"] = OBSERVERS[observer]
        r["treatment_name"] = TREATMENTS[treatment]
        if late:
            r["path"] = path
        if r["release_hi"]:
            r["offer_to_thaw"] = relative(r["release_lo"], r["release_hi"], r["offer_lo"], r["offer_hi"])
            r["tap_after_thaw"] = relative(r["read_lo"], r["read_hi"], r["release_lo"], r["release_hi"])
            if observer == 6:
                last_clear = r["negative_lo"] or r["release_lo"]
                if r["read_value"] & 0x20:
                    r["irq_after_thaw"] = relative(last_clear, r["read_hi"], r["release_lo"], r["release_hi"])
                else:
                    r["irq_clear_through"] = signed(last_clear, r["release_hi"])
            if observer == 0:
                r["cursor"] = r["read_value"] - report["from"]
        rows.append(r)
    report.update(profile=profile, rows=rows, sha256=sha256(raw).hexdigest())
    return report


def comparison(report, control, exposed):
    observer = exposed["observer"]
    item = dict(visit=exposed["visit"], arm=exposed["arm"], observer=OBSERVERS[observer], age=exposed["age"],
                treatment=exposed.get("path", exposed["treatment_name"]),
                control=control.get("path", control["treatment_name"]),
                treatment_value=exposed["read_value"], control_value=control["read_value"],
                offer_to_thaw_overlap=intersection(control["offer_to_thaw"], exposed["offer_to_thaw"]),
                tap_overlap=intersection(control["tap_after_thaw"], exposed["tap_after_thaw"]),
                frozen_cursors=[r["frozen_current"] - report["from"] for r in (control, exposed)])
    if observer == 0:
        item["signed_cursor_bytes"] = exposed["cursor"] - control["cursor"]
    if "irq_after_thaw" in control and "irq_after_thaw" in exposed:
        lo, hi = exposed["irq_after_thaw"]
        c_lo, c_hi = control["irq_after_thaw"]
        item["signed_irq_delta"] = [lo - c_hi, hi - c_lo]
    elif "irq_clear_through" in control and "irq_after_thaw" in exposed:
        item["signed_irq_delta"] = [None, exposed["irq_after_thaw"][1] - control["irq_clear_through"]]
    elif "irq_after_thaw" in control and "irq_clear_through" in exposed:
        item["signed_irq_delta"] = [exposed["irq_clear_through"] - control["irq_after_thaw"][1], None]
    return item


def comparisons(report):
    complete = [r for r in report["rows"] if "tap_after_thaw" in r]
    pairs = []
    if report["profile"] == "TEQ2":
        rows = {(r["visit"], r["age"], r["observer"], r["path"]): r for r in complete}
        for (visit, age, observer, path), exposed in rows.items():
            for _, _, control_path in LATE_PATHS:
                if control_path == path:
                    break
                if control := rows.get((visit, age, observer, control_path)):
                    pairs.append(comparison(report, control, exposed))
        return pairs
    rows = {(r["visit"], r["arm"], r["treatment"], r["age"], r["observer"]): r for r in complete}
    for (visit, arm, treatment, age, observer), exposed in rows.items():
        for control in range(treatment):
            if baseline := rows.get((visit, arm, control, age, observer)):
                pairs.append(comparison(report, baseline, exposed))
    return pairs


def check(report):
    profile = report["profile"]
    if report["errors"] or report["completed"] != report["count"]:
        affected = [(r["sequence"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
        raise ValueError(f"{profile} {report['completed']}/{report['count']}, mask {report['errors']:#x}, {affected[:20]}")
    if (report["end"] - report["from"], report["pc"], report["vi_control"] & 3, report["vi_h_start"]) != (
            0x1800, 0x801a3000, 0, 0):
        raise ValueError(f"{profile} layout or quiet video")
    hashes = {}
    for r in report["rows"]:
        end = report["end"]
        treatment = r["treatment"]
        start_reg = 0xa4100000 if treatment == 2 else 0xa410000c
        end_reg, value = (0xa4100004, end) if treatment else (0xa410000c, 0)
        expected_pixel = 0x71377137 if r["arm"] == 2 else 0x19ab19ab
        retired = r["settled_mi"] & 0x20
        settled_pixel = expected_pixel if retired else 0x19ab19ab
        if not retired and treatment != 2:
            if (not r["resumed_mi"] & 0x20 or r["resumed_ack"] & 0x20 or
                    (r["resumed_first"], r["resumed_last"]) != (expected_pixel, expected_pixel)):
                raise ValueError(f"{profile} old tail did not recover at visit {r['sequence']}")
        address = (0xa4100008, 0xa410000c, 0xa4100004, 0xa4300008,
                   0xa0000000 | report["surface"], 0xa0000000 | (report["surface"] + 4092), 0xa4300008)
        if ((r["start_reg"], r["end_reg"], r["value"], r["start_value"]) !=
                (start_reg, end_reg, value, end if treatment == 2 else 0)
                or (r["read_reg"], r["tap_age"], r["poll"]) !=
                (address[r["observer"]], r["age"], int(r["observer"] == 6))
                or r["frozen_current"] != r["before_current"] or r["frozen_pixel"] != 0x19ab19ab
                or r["frozen_end"] != end or r["frozen_mi"] & 0x20
                or r["recovery_current"] != end + 8 or not r["recovery_mi"] & 0x20
                or r["recovery_ack"] & 0x20 or r["guard_errors"]
                or (r["first_pixel"], r["last_pixel"]) != (settled_pixel, settled_pixel)
                or hashes.setdefault(r["arm"], r["command_hash"]) != r["command_hash"]):
            raise ValueError(f"{profile} witness mismatch at visit {r['sequence']}")

    if profile == "TEQ2":
        if (report["from"], report["surface"], hashes) != (0x1A0000, 0x1A1850, {1: 0x4F0C982B, 4: 0x3E0C982B}):
            raise ValueError("TEQ2 changed command layout or list bytes")
        for p in comparisons(report):
            if (not p["offer_to_thaw_overlap"] or p["frozen_cursors"][0] != p["frozen_cursors"][1]
                    or (p["observer"] != "dp_edge" and not p["tap_overlap"])):
                raise ValueError(f"TEQ2 unmatched aperture {p}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["comparisons"] = comparisons(report)
    if args.check:
        check(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
