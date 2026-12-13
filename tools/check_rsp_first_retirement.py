"""Decode fixed first-retirement, release and two-length RSP apertures."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_rsp_vector_dma import HEADER, HEADER_NAMES, ROW, ROW_NAMES, WORKERS, difference, edge, interval, signed

SCALAR = ("first", "later", "sham")
OBSERVERS = {
    0: "sig0", 1: "mi_sp", 8: "pre_halt", 9: "post_halt", 10: "marker",
    11: "quick_marker", 12: "quick_halt", 13: "quick_mi_sp", 14: "pre_marker",
}
SCALAR_TAPS = (
    [(8, 224), (12, 0), (9, 0), (9, 8), (14, 224), (11, 0)] +
    [(10, n) for n in (0, 1, 2, 3, 4, 6, 8, 10, 12, 16, 24, 32, 48, 64)] +
    [(13, 0)] + [(1, n) for n in (0, 8, 16, 24, 40, 64)]
)
SIG = (7312, 10772)
IRQ = (14622, 21530)
SIG_OFFSETS = (-64, -40, -24, -12, -6, 0, 6, 12, 24, 40, 64)
IRQ_OFFSETS = (-80, -32, 0, 32, 80)
ASSERTED = {
    "release": lambda word: not (word & 1) or bool(word & 2),
    "marker": lambda word: word == 0x51AD23C0,
    "mi_sp": lambda word: bool(word & 1),
    "sig0": lambda word: bool(word & 0x80),
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def decode(data):
    header = HEADER.unpack_from(data)
    p = dict(zip(HEADER_NAMES, header))
    require(p["magic"] == 0x52465231 and p["mode"] == 40 and p["version"] == 1 and
            p["row_bytes"] == ROW.size and len(data) == HEADER.size + p["count"] * ROW.size,
            "First retirement packet header or size")
    p["workers"] = dict(zip(WORKERS, (header[20:36], header[36:52])))
    p["rows"] = rows = []
    groups = defaultdict(list)
    for words in ROW.iter_unpack(data[HEADER.size:]):
        r = dict(zip(ROW_NAMES, words))
        key = r["key"]
        vector = bool(key & 0x4000)
        r["program"] = WORKERS[(key >> 5) & 1] if vector else SCALAR[(key >> 11) & 3]
        r["length"] = (256 if key & 0x800 else 512) if vector else 0
        r["visit"] = (key >> 8) & 1
        r["phase"] = (key >> 9) & 3
        r["sample"] = OBSERVERS[r["observer"]]
        r["tap"] = interval(r, "tap", "release")
        r["release_from_edge"] = interval(r, "release", "edge")
        r["release_age"] = signed(r["release_lo"], r["edge_hi"])
        r["tap_width"] = signed(r["tap_hi"], r["tap_lo"])
        rows.append(r)
        if r["flags"]:
            continue
        event = r["sample"].removeprefix("quick_").removeprefix("pre_")
        if event.endswith("halt"):
            event = "release"
        groups[(r["program"], r["length"], r["visit"], r["phase"], event)].append(r)
    edges = {}
    for cohort, taps in groups.items():
        event = cohort[-1]
        e = edge(taps, lambda r: ASSERTED[event](r["value"]))
        ages = sorted({r["release_age"] for r in (e["clear"], e["set"]) if r})
        edges[cohort] = {"cohort": cohort, "release_ages": ages, **e}
    p["edges"] = list(edges.values())
    p["contrasts"] = contrasts(edges)
    return p


def contrasts(edges):
    result = []
    for key, record in edges.items():
        program, length, visit, phase, event = key
        if program == "later" and event in ("marker", "mi_sp", "release"):
            control = ("first", 0, visit, phase, event)
        elif length == 512:
            control = (program, 256, visit, phase, event)
        else:
            continue
        baseline = edges.get(control)
        if baseline is None or None in (*record["window"], *baseline["window"]):
            continue
        ages = sorted(set(record["release_ages"] + baseline["release_ages"]))
        result.append(dict(cohort=key, control=control, release_ages=ages, same_release_age=len(ages) == 1,
                           delta=difference(record["window"], baseline["window"])))
    return result


def check(p):
    require(not p["failed"], f"Guest flags {p['failed']:#x}")
    actual = defaultdict(list)
    for r in p["rows"]:
        require(not r["flags"], f"Failed visit {r['key']:#x}/{r['observer']}/{r['target']}")
        actual[r["program"], r["length"], r["visit"], r["phase"]].append((r["observer"], r["target"]))
    require(len(actual) == (len(SCALAR) + 2 * len(WORKERS)) * 2 * 4, "Missing fixed cohorts")
    for (name, length, visit, phase), taps in actual.items():
        if length:
            w = WORKERS.index(name)
            scale = 2 if length == 256 else 1
            expected = [(0, SIG[w] // scale + n) for n in SIG_OFFSETS] + [
                (1, IRQ[w] // scale + n) for n in IRQ_OFFSETS
            ]
        else:
            expected = SCALAR_TAPS
        require(taps == (expected if not visit else expected[::-1]),
                f"Fixed tap schedule {name}/{length}/{visit}/{phase}")
    require(p["cpu"] == 0x801A8000 and p["tap"] % 32 == 4, "Sampler cache placement")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
