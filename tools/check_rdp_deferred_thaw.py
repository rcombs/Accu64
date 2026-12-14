#!/usr/bin/env python3
"""Decode the TEQ1 equal-END thaw apertures and queued-minus-sham contrasts."""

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


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(lo, hi, base_lo, base_hi):
    return [signed(lo, base_hi), signed(hi, base_lo)]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) != HEADER.size + 2 * ARMS * ROW.size:
        raise ValueError("TEQ1 packet size")
    keys = "magic version count completed errors stride from end surface pc vi_control vi_h_start".split()
    report = dict(zip(keys, HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["count"], report["stride"]) !=
            (0x54455131, 1, 2 * ARMS, ROW.size) or report["completed"] > report["count"]):
        raise ValueError("TEQ1 packet layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, ARMS)
        seq = visit * ARMS + (ARMS - slot if visit else slot + 1)
        if not words[0]:
            if any(words) or seq <= report["completed"]:
                raise ValueError(f"TEQ1 missing visit {seq}")
            continue
        block, tap = divmod(slot, len(CUTS))
        age, observer = CUTS[tap]
        if words[:6] != (seq, visit, 1 + block // len(TREATMENTS), block % len(TREATMENTS), observer, age) or seq > report["completed"]:
            raise ValueError(f"TEQ1 schedule at visit {seq}")
        r = dict(zip(FIELDS, words, strict=True))
        r["observer_name"] = OBSERVERS[observer]
        r["treatment_name"] = TREATMENTS[r["treatment"]]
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
    report.update(profile="TEQ1", rows=rows, sha256=sha256(raw).hexdigest())
    return report


def comparisons(report):
    rows = {(r["visit"], r["arm"], r["treatment"], r["age"], r["observer"]): r
            for r in report["rows"] if "tap_after_thaw" in r}
    pairs = []
    for (visit, arm, treatment, age, observer), exposed in rows.items():
        for control in range(treatment):
            sham = rows.get((visit, arm, control, age, observer))
            if not sham:
                continue
            item = dict(visit=visit, arm=arm, observer=OBSERVERS[observer], age=age,
                        treatment=TREATMENTS[treatment], control=TREATMENTS[control],
                        treatment_value=exposed["read_value"], control_value=sham["read_value"],
                        offer_to_thaw_overlap=intersection(sham["offer_to_thaw"], exposed["offer_to_thaw"]),
                        tap_overlap=intersection(sham["tap_after_thaw"], exposed["tap_after_thaw"]),
                        frozen_cursors=[r["frozen_current"] - report["from"] for r in (sham, exposed)])
            if observer == 0:
                item["signed_cursor_bytes"] = exposed["cursor"] - sham["cursor"]
            if "irq_after_thaw" in sham and "irq_after_thaw" in exposed:
                lo, hi = exposed["irq_after_thaw"]
                c_lo, c_hi = sham["irq_after_thaw"]
                item["signed_irq_delta"] = [lo - c_hi, hi - c_lo]
            elif "irq_clear_through" in sham and "irq_after_thaw" in exposed:
                item["signed_irq_delta"] = [None, exposed["irq_after_thaw"][1] - sham["irq_clear_through"]]
            elif "irq_after_thaw" in sham and "irq_clear_through" in exposed:
                item["signed_irq_delta"] = [exposed["irq_clear_through"] - sham["irq_after_thaw"][1], None]
            pairs.append(item)
    return pairs


def check(report):
    if report["errors"] or report["completed"] != report["count"]:
        affected = [(r["sequence"], hex(r["errors"])) for r in report["rows"] if r["errors"]]
        raise ValueError(f"TEQ1 {report['completed']}/{report['count']}, mask {report['errors']:#x}, {affected[:20]}")
    if (report["end"] - report["from"], report["pc"], report["vi_control"] & 3, report["vi_h_start"]) != (
            0x1800, 0x801a3000, 0, 0):
        raise ValueError("TEQ1 layout or quiet video")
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
                raise ValueError(f"TEQ1 old tail did not recover at visit {r['sequence']}")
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
            raise ValueError(f"TEQ1 witness mismatch at visit {r['sequence']}")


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
