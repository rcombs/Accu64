#!/usr/bin/env python3
"""Decode MRW1 mixed SP DMA offers, data publication and mapped fetch."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER_FIELDS = """
magic version count complete flags stride read_source write_dest read_local write_local
first_pc second_pc probe_pc cpu_pc cpu_read cpu_dpc commands command_end
vi_control vi_h vi_v vi_beam mi_mask
""".split()
ROW_FIELDS = """
sequence flags visit mapped write_first gap enabled observer cut
before_status before_mem before_dram before_rd before_wr ri_before ri_after
release_lo release_hi end_lo end_hi tap_lo tap_hi negative_lo negative_hi cause_or_read
dp_drain_lo dp_drain_hi sample at_second_busy worker_left sp_status sp_pc sp_mem sp_dram sp_rd sp_wr
raw_mi current dpc_status ack read_ram_hash read_dmem_hash write_ram_hash write_dmem_hash
""".split()
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS)}I")
OBSERVERS = ("first_marker", "second_marker", "full", "busy", "read_tail", "write_word", "current")
CUTS = ((0, 0), (1, 0), (2, 1), (2, 8), (3, 1), (3, 12), (3, 60), (3, 120),
        (4, 1), (4, 28), (4, 72), (4, 88), (4, 120)) + tuple((o, age) for o in (5, 6)
                                                    for age in (48, 80, 128, 192, 240))
ARMS = 32 * len(CUTS)
HISTORIES = ("none", "first_only", "second_only", "both")


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def relative(r, edge):
    return [signed(r[f"{edge}_lo"], r["release_hi"]), signed(r[f"{edge}_hi"], r["release_lo"])]


def overlap(windows):
    lo, hi = max(w[0] for w in windows), min(w[1] for w in windows)
    return [lo, hi] if lo <= hi else None


def diff(a, b):
    return [None if a[0] is None or b[1] is None else a[0] - b[1],
            None if a[1] is None or b[0] is None else a[1] - b[0]]


def tag(seed, word):
    return seed ^ (word * 0x39CB76F1 & 0xFFFFFFFF)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated MRW1 header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if ((report["magic"], report["version"], report["count"], report["stride"]) != (0x4D525731, 1, 2 * ARMS, ROW.size)
            or report["complete"] > report["count"] or len(raw) != HEADER.size + report["complete"] * ROW.size):
        raise ValueError("Unexpected MRW1 packet layout")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, ARMS)
        if visit:
            slot = ARMS - slot - 1
        group, cut = divmod(slot, len(CUTS))
        observer, age = CUTS[cut]
        mapped, write_first, gap, enabled = group // 16, group // 8 % 2, 3 + 160 * (group // 4 % 2), group % 4
        r = dict(zip(ROW_FIELDS, words, strict=True))
        schedule = (index + 1, visit, mapped, write_first, gap, enabled, observer, age)
        if tuple(r[k] for k in ("sequence", "visit", "mapped", "write_first", "gap", "enabled", "observer", "cut")) != schedule:
            raise ValueError(f"MRW1 unexpected schedule at visit {index + 1}")
        r.update(observer_name=OBSERVERS[observer], history=HISTORIES[enabled],
                 order="write_read" if write_first else "read_write")
        if r["release_hi"]:
            r["end_after_release"] = relative(r, "end")
            r["tap_after_release"] = relative(r, "tap")
            if observer <= 4 and r["cause_or_read"] & 0x400:
                r["marker_after_release"] = [signed(r["negative_lo"], r["release_hi"]) if r["negative_hi"] else None,
                                             r["tap_after_release"][1]]
            if observer == 6:
                r["cursor_bytes"] = signed(r["sample"], report["commands"])
            if observer in (4, 5):
                tags = ((0x1CDF52A9, 0x76C44D23, 79) if observer == 4 else (0x67455321, 0x11335577, 1))
                old, new = (tag(seed, tags[2]) for seed in tags[:2])
                r["publication"] = {old: "old", new: "new"}.get(r["sample"], "other")
            if r["dp_drain_hi"]:
                r["dp_drain_after_end"] = [signed(r["dp_drain_lo"], r["end_hi"]),
                                           signed(r["dp_drain_hi"], r["end_lo"])]
        rows.append(r)
    report.update(magic="MRW1", sha256=sha256(raw).hexdigest(), rows=rows)
    return report


def comparisons(report):
    cells = defaultdict(dict)
    for r in report["rows"]:
        if "tap_after_release" in r:
            cells[(r["visit"], r["mapped"], r["order"], r["gap"], r["observer_name"], r["cut"])][r["enabled"]] = r
    quartets = []
    for (visit, mapped, order, gap, observer, cut), arms in cells.items():
        if len(arms) != 4:
            continue
        rows = [arms[i] for i in range(4)]
        item = dict(visit=visit, mapped=mapped, order=order, gap=gap, observer=observer, cut=cut,
                    samples=[r["sample"] for r in rows],
                    end_overlap=overlap([r["end_after_release"] for r in rows]))
        if observer in ("write_word", "current"):
            item["tap_overlap"] = overlap([r["tap_after_release"] for r in rows])
        if observer == "current":
            none, first, second, both = [r["cursor_bytes"] for r in rows]
            item.update(first_minus_none=first - none, second_minus_none=second - none,
                        both_minus_none=both - none, interaction=both - first - second + none)
        if observer == "first_marker":
            item["isolated_first_busy_at_second"] = rows[1]["at_second_busy"]
        if observer in ("write_word", "read_tail"):
            item["publication"] = [r["publication"] for r in rows]
        if "marker_after_release" in rows[3]:
            item["marker_delta"] = {r["history"]: diff(rows[3]["marker_after_release"], r["marker_after_release"])
                                    for r in rows[:3] if "marker_after_release" in r}
        quartets.append(item)

    sequences = []
    for (visit, mapped, order, gap, observer, cut), arms in cells.items():
        if not mapped or gap != 3 or observer != "current":
            continue
        drained = cells.get((visit, mapped, order, 163, observer, cut), {})
        if 3 in arms and 3 in drained:
            a, b = arms[3], drained[3]
            sequences.append(dict(visit=visit, order=order, cut=cut,
                                  end_overlap=overlap([a["end_after_release"], b["end_after_release"]]),
                                  tap_overlap=overlap([a["tap_after_release"], b["tap_after_release"]]),
                                  tight_minus_drained_bytes=a["cursor_bytes"] - b["cursor_bytes"]))
    return {"quartets": quartets, "tight_vs_drained": sequences}


def check(report):
    if report["flags"] or report["complete"] != report["count"]:
        errors = [(r["sequence"], hex(r["flags"])) for r in report["rows"] if r["flags"]]
        raise ValueError(f"MRW1 completed {report['complete']}/{report['count']}, "
                         f"flags {report['flags']:#x}, affected visits {errors[:24]}")
    if (report["read_source"], report["write_dest"], report["read_local"], report["write_local"],
        report["commands"], report["command_end"], report["cpu_pc"], report["vi_control"] & 3,
        report["vi_h"], report["vi_v"], report["mi_mask"]) != (
            0x1B97E0, 0x1B9BE0, 0x400, 0x600, 0x1BA000, 0x1BA800, 0x801DB000, 0, 0, 0x03FF0000, 1):
        raise ValueError("Unexpected MRW1 placement or quiet state")
    hashes = {}
    for r in report["rows"]:
        enabled = r["enabled"]
        rd = bool(enabled & (2 if r["write_first"] else 1))
        wr = bool(enabled & (1 if r["write_first"] else 2))
        sig = (r["read_ram_hash"], r["read_dmem_hash"], r["write_ram_hash"], r["write_dmem_hash"])
        if ((r["sp_status"] & 15) != 3 or r["worker_left"] or (r["raw_mi"] & 0x21) != (0x21 if r["mapped"] else 1)
                or r["current"] != report["command_end" if r["mapped"] else "commands"] or r["ack"] & 0x21
                or hashes.setdefault((rd, wr), sig) != sig or r["at_second_busy"] > 1
                or r.get("publication") == "other"):
            raise ValueError(f"MRW1 functional mismatch at visit {r['sequence']}")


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
