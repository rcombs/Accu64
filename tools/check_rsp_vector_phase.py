"""Decode #1516 RVP1 fixed resident release, marker and signal apertures."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_rsp_vector_dma import HEADER, HEADER_NAMES, ROW, ROW_NAMES, WORKERS, difference, edge, interval, signed

FORMS = ("original", "split-sham", "split-marker")
OBSERVERS = {0: "sig0", 1: "mi_sp", 7: "current", 8: "pre_release", 9: "post_release", 10: "marker"}
ASSERTED = {"sig0": lambda v: bool(v & 0x80), "mi_sp": lambda v: bool(v & 1),
            "release": lambda v: not (v & 1), "marker": lambda v: v == 0x400}
SIGNAL_OFFSETS = (-64, -40, -24, -12, -6, 0, 6, 12, 18, 30, 56)
MARKER_OFFSETS = (-64, -32, -8, 0, 8, 32, 64)
CENTERS = {"sig0": (7312, 10772), "mi_sp": (14622, 21530), "marker": (3656, 5386)}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def members(record):
    return [row for row in (record["clear"], record["set"]) if row]


def aperture(rows, field):
    lo = max(row[field][0] for row in rows)
    hi = min(row[field][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def decode(data):
    header = HEADER.unpack_from(data)
    p = dict(zip(HEADER_NAMES, header))
    require(p["magic"] == 0x52565031 and p["mode"] == 36 and p["version"] == 1 and
            p["row_bytes"] == ROW.size and len(data) == HEADER.size + p["count"] * ROW.size, "RVP1 header or size")
    p["workers"] = dict(zip(WORKERS, (header[20:36], header[36:52])))
    p["rows"] = rows = []
    groups = defaultdict(list)
    for words in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_NAMES, words))
        key = row["key"]
        row["worker"] = WORKERS[(key >> 5) & 1]
        row["joint"] = bool(key & 1)
        row["visit"] = (key >> 8) & 1
        row["phase"] = (key >> 9) & 3
        row["form"] = FORMS[key >> 11]
        row["sample"] = OBSERVERS[row["observer"]]
        row["tap"] = interval(row, "tap", "release")
        row["release_from_edge"] = interval(row, "release", "edge")
        row["release_age"] = signed(row["release_lo"], row["edge_hi"])
        row["sp_offer"] = interval(row, "a", "release")
        row["dp_offer"] = interval(row, "b", "release")
        row["sp_minus_dp_offer"] = interval(row, "a", "b")
        row["tap_width"] = signed(row["tap_hi"], row["tap_lo"])
        rows.append(row)
        if row["flags"] or row["sample"] == "current":
            continue
        event = row["sample"]
        if event in ("pre_release", "post_release"):
            event = "release"
        cohort = (row["worker"], row["joint"], row["visit"], row["phase"], row["form"], event)
        groups[cohort].append(row)
    edges = {}
    for group, samples in groups.items():
        edge_type = group[-1]
        result = edge(samples, lambda row: ASSERTED[edge_type](row["value"]))
        record = {"cohort": group, **result}
        times = members(record)
        record["release_aperture"] = aperture(times, "release_from_edge") if times else None
        record["release_ages"] = sorted({row["release_age"] for row in times})
        edges[group] = record
    p["edges"] = list(edges.values())
    p["contrasts"] = contrast_edges(edges)
    return p


def contrast_edges(edges):
    result = []
    for group, probe in edges.items():
        worker, joint, visit, phase, form, event = group
        candidates = []
        if joint:
            candidates.append(("both-minus-quiet", (worker, False, visit, phase, form, event)))
        if form == "split-marker" and event in ("sig0", "mi_sp"):
            candidates.append(("store-minus-split-sham", (worker, joint, visit, phase, "split-sham", event)))
        if form == "split-sham" and event in ("sig0", "mi_sp"):
            candidates.append(("split-sham-minus-original", (worker, joint, visit, phase, "original", event)))
        for name, control in candidates:
            baseline = edges.get(control)
            if baseline is None or None in probe["window"] or None in baseline["window"]:
                continue
            times = members(probe) + members(baseline)
            result.append({"kind": name, "cohort": group, "control": control,
                           "release_aperture": aperture(times, "release_from_edge"),
                           "equal_release_age": len({row["release_age"] for row in times}) == 1,
                           "delta": difference(probe["window"], baseline["window"])})
    return result


def check(report):
    require(not report["failed"], f"Guest flags {report['failed']:#x}")
    expected = (
        [("original", "pre_release", 224), ("original", "post_release", 0), ("original", "post_release", 8)] +
        [(form, "sig0", delta) for form in FORMS for delta in SIGNAL_OFFSETS] +
        [("split-marker", "marker", delta) for delta in MARKER_OFFSETS] +
        [("original", "mi_sp", delta) for delta in (-64, 0, 64)] +
        [(form, "mi_sp", delta) for form in FORMS[1:] for delta in (-64, 64)] +
        [("original", "current", age) for age in (112, 248)]
    )
    by_cohort = defaultdict(list)
    for row in report["rows"]:
        require(not row["flags"] and row["key"] & 11 in (8, 11), "Malformed RVP1 visit")
        key = (row["visit"], row["worker"], row["joint"], row["phase"])
        event = row["sample"]
        offset = row["target"] - CENTERS.get(event, (0, 0))[WORKERS.index(row["worker"])]
        by_cohort[key].append((row["form"], event, offset))
    require(len(by_cohort) == 32, "Missing phase cohort")
    for key, found in by_cohort.items():
        require(found == (expected if not key[0] else expected[::-1]), f"Incomplete fixed visits {key}")
    require(report["cpu"] == 0x801a8000 and report["tap"] % 32 == 4, "Sampler cache layout")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    print(json.dumps(report, indent=2))
    if args.check:
        check(report)


if __name__ == "__main__":
    main()
