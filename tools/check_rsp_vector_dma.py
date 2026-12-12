"""Decode #1516 RVD1 one-shot deadline and mapped-DMA progress captures."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">52I")
ROW = Struct(">34I")
HEADER_NAMES = (
    "magic version mode count failed row_bytes imem body signal break_pc cpu release offer_a offer_b tap "
    "list same_page other_page transfer_bytes local"
).split()
ROW_NAMES = (
    "key observer target flags edge_lo edge_hi video_stop release_lo release_hi "
    "a_lo a_hi b_lo b_hi tap_lo tap_hi value close ri_before ri_after "
    "mi ack pc status mem cursor len start end current dp_status worker_hash local_hash guard_left guard_right"
).split()
OBSERVERS = ("sig0", "mi_sp", "register", "sp_status", "sp_dram", "dmem_first", "dmem_last", "current")
WORKERS = ("mac", "lqv")
REQUESTS = ("quiet", "sp", "dp", "both")
TAPS = 13
AGES = (64, 82, 96, 112, 136, 176, 248)
LIMITS = (512, 12000, 23000)
SP_BUSY = 4
OLD_WORD = 0xB489A8E5


def signed(end, start):
    return ((end - start + (1 << 31)) & 0xffffffff) - (1 << 31)


def interval(row, event, reference):
    return [signed(row[event + "_lo"], row[reference + "_hi"]),
            signed(row[event + "_hi"], row[reference + "_lo"])]


def difference(first, second):
    return [first[0] - second[1], first[1] - second[0]]


def intersection(first, second):
    lo = max(first[0], second[0])
    hi = min(first[1], second[1])
    return [lo, hi] if lo <= hi else None


def word(index):
    return 0x65F7E417 ^ ((index * 0x11337795) & 0xffffffff)


def decode(data):
    header = HEADER.unpack_from(data)
    result = dict(zip(HEADER_NAMES, header))
    if (result["magic"] != 0x52564431 or result["version"] != 1 or result["mode"] not in (8, 12, 16) or
            result["row_bytes"] != ROW.size or len(data) != HEADER.size + result["count"] * ROW.size):
        raise ValueError("Invalid RVD1 header or size")
    result["sha256"] = sha256(data).hexdigest()
    result["workers"] = dict(zip(WORKERS, (header[20:36], header[36:52])))
    result["rows"] = rows = []
    for values in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_NAMES, values))
        key = row["key"]
        if key > 63 or row["observer"] >= len(OBSERVERS):
            raise ValueError("Invalid cohort or observer")
        row["worker"] = WORKERS[key >> 5]
        row["placement"] = "different_page" if key & 8 else "same_page"
        row["source"] = result["other_page" if key & 8 else "same_page"]
        row["visit"] = (key >> 4) & 1
        row["first"] = "dp" if row["visit"] else "sp"
        row["second"] = "sp" if row["visit"] else "dp"
        row["gap"] = 24 if key & 4 else 0
        row["request"] = REQUESTS[key & 3]
        row["sample"] = OBSERVERS[row["observer"]]
        row["release_from_edge"] = interval(row, "release", "edge")
        row["sp_offer"] = interval(row, "b" if row["visit"] else "a", "release")
        row["dp_offer"] = interval(row, "a" if row["visit"] else "b", "release")
        row["sp_minus_dp_offer"] = interval(row, "b", "a") if row["visit"] else interval(row, "a", "b")
        row["tap"] = interval(row, "tap", "release")
        row["tap_width"] = signed(row["tap_hi"], row["tap_lo"])
        row["ri_bank"] = (row["ri_before"] >> 16) & 1
        row["value_meaning"] = meaning(result, row)
        rows.append(row)
    return result


def meaning(report, row):
    value = row["value"]
    sample = row["sample"]
    if sample == "register":
        return "sham"
    if sample == "sig0":
        return "set" if value & 0x80 else "clear"
    if sample == "mi_sp":
        return "set" if value & 1 else "clear"
    if sample == "sp_status":
        return "busy" if value & SP_BUSY else "idle"
    if sample == "sp_dram":
        return value - row["source"]
    if sample.startswith("dmem_"):
        return "old" if value == OLD_WORD else "new"
    return value - report["list"]


def issues(report):
    errors = []
    first = 32 if report["mode"] == 16 else 0
    keys = range(first, 64 if report["mode"] == 8 else first + 32)
    rows = defaultdict(list)
    for row in report["rows"]:
        rows[row["key"], row["observer"]].append(row)
        if row["flags"]:
            errors.append(f'key {row["key"]} {row["sample"]} +{row["target"]}: flags {row["flags"]:#x}')
    if report["failed"] and not errors:
        errors.append(f'run flags {report["failed"]:#x}')
    if report["mode"] == 8:
        for key in keys:
            for observer in range(2):
                found = rows[key, observer]
                anchors = {row["target"]: row["value_meaning"] for row in found[:2]}
                if len(found) != TAPS or anchors != {LIMITS[0]: "clear", LIMITS[observer + 1]: "set"}:
                    errors.append(f"incomplete deadline {key}/{OBSERVERS[observer]}")
    else:
        for key in keys:
            for observer in range(2, len(OBSERVERS)):
                if sorted(row["target"] for row in rows[key, observer]) != list(AGES):
                    errors.append(f"incomplete progress {key}/{OBSERVERS[observer]}")
    return errors


def edge(rows, is_asserted):
    """Complementary one-shot apertures. Keep any inversion visible."""
    low = [row for row in rows if not is_asserted(row)]
    high = [row for row in rows if is_asserted(row)]
    lo = max(low, key=lambda row: row["tap"][0], default=None)
    hi = min(high, key=lambda row: row["tap"][1], default=None)
    return {
        "window": [lo["tap"][0] if lo else None, hi["tap"][1] if hi else None],
        "clear": lo, "set": hi,
    }


def deadline_edges(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        if row["observer"] < 2 and not row["flags"]:
            groups[row["key"], row["sample"]].append(row)
    return {key: edge(rows, lambda r: r["value_meaning"] == "set") for key, rows in groups.items()}


def matched(first, second):
    return all(intersection(a["release_from_edge"], b["release_from_edge"])
               for a in (first["clear"], first["set"]) for b in (second["clear"], second["set"])
               if a and b)


def contrasts(edges):
    for (key, event), quiet in sorted(edges.items()):
        if key & 3 or None in quiet["window"]:
            continue
        group = [edges.get((key + stimulus, event)) for stimulus in range(1, 4)]
        if not all(g and None not in g["window"] for g in group):
            continue
        sp, dp, both = group
        yield dict(key=key, event=event, worker=WORKERS[key >> 5],
                   quiet=quiet["window"], sp=sp["window"], dp=dp["window"], both=both["window"],
                   sp_minus_quiet=difference(sp["window"], quiet["window"]),
                   dp_minus_quiet=difference(dp["window"], quiet["window"]),
                   both_minus_quiet=difference(both["window"], quiet["window"]),
                   interaction=difference(difference(both["window"], sp["window"]),
                                          difference(dp["window"], quiet["window"])),
                   overlapping_release=all(matched(quiet, g) for g in group))


def progress_edges(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        if row["observer"] > 2 and not row["flags"]:
            groups[row["key"], row["sample"]].append(row)
    for (key, sample), rows in sorted(groups.items()):
        if sample == "sp_status":
            checks = {"first_busy": lambda r: r["value_meaning"] == "busy"}
        elif sample in ("sp_dram", "current"):
            checks = {"advance": lambda r: r["value_meaning"] > 0,
                      "terminal": lambda r: r["value_meaning"] == report["transfer_bytes"]}
        else:
            checks = {"new_word": lambda r: r["value_meaning"] == "new"}
        for name, predicate in checks.items():
            e = edge(rows, predicate)
            if sample == "sp_status":
                # A late idle response cannot act as pre-BUSY evidence.
                first = e["set"]
                e["clear"] = max((r for r in rows if not predicate(r) and first and r["target"] < first["target"]),
                                 key=lambda r: r["tap"][0], default=None)
                e["window"][0] = e["clear"]["tap"][0] if e["clear"] else None
                last_busy = max((r for r in rows if predicate(r)), key=lambda r: r["target"], default=None)
                retire = edge([r for r in rows if last_busy and r["target"] >= last_busy["target"]],
                              lambda r: not predicate(r))
                yield dict(key=key, observer=sample, event="retire", **retire)
            yield dict(key=key, observer=sample, event=name, **e)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    errors = issues(report)
    print(f'RVD1 parameter {report["mode"]}, {report["count"]} visits, guest flags {report["failed"]:#x}')
    if report["mode"] == 8:
        edges = deadline_edges(report)
        report["edges"] = [dict(key=key, event=event, **value) for (key, event), value in sorted(edges.items())]
        report["contrasts"] = list(contrasts(edges))
        print(f'{len(edges)} deadline searches, {len(report["contrasts"])} signed contrasts')
    else:
        report["progress"] = list(progress_edges(report))
    for error in errors[:8]:
        print(error)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return 1 if args.check and errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
