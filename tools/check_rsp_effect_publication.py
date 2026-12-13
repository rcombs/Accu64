"""Decode quiet RSP DMEM, HALT/BROKE and raw MI.SP publication apertures."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rsp_first_retirement import require
from check_rsp_vector_dma import HEADER, HEADER_NAMES, ROW, ROW_NAMES, difference, edge, intersection, interval

FORMS = ("first", "middle", "later", "sham", "delayed_break")
PRE_HALT, PRE_MARKER, MARKER, STATUS, IRQ = 8, 14, 10, 9, 1
OBSERVERS = {PRE_HALT: "pre_halt", PRE_MARKER: "pre_marker", MARKER: "marker",
             STATUS: "sp_status", IRQ: "mi_sp"}
NO_IRQ = 1 << 14
GATE = 0x100
MARKER_TAPS = (0, 1, 2, 3, 4, 5, 6, 8, 12, 16, GATE + 40)
COMPLETION_TAPS = (0, 4, 8, 16, 28, GATE + 24, GATE + 48)
MARKER_WORD = 0x51AD23C0


def events(row):
    value = row["value"]
    if row["observer"] in (PRE_MARKER, MARKER):
        return {"marker": value == MARKER_WORD}
    if row["observer"] == STATUS:
        return {"halt": bool(value & 1), "broke": bool(value & 2)}
    if row["observer"] == IRQ:
        return {"mi_sp": bool(value & 1)}
    return {}


def decode(data):
    require(len(data) >= HEADER.size, "Short RPE1 header")
    p = dict(zip(HEADER_NAMES, HEADER.unpack_from(data)))
    require((p["magic"], p["version"], p["mode"], p["row_bytes"]) == (0x52504531, 1, 44, ROW.size)
            and len(data) == HEADER.size + p["count"] * ROW.size, "RPE1 header or row size")
    p["sha256"] = sha256(data).hexdigest()
    p["rows"] = rows = []
    groups = defaultdict(list)
    for words in ROW.iter_unpack(data[HEADER.size:]):
        r = dict(zip(ROW_NAMES, words))
        key = r["key"]
        form = (key >> 11) & 7
        require(form < len(FORMS) and r["observer"] in OBSERVERS, "Invalid RPE1 cohort or observer")
        r["program"] = FORMS[form]
        r["phase"] = (key >> 9) & 3
        r["visit"] = (key >> 8) & 1
        r["irq_on_break"] = not bool(key & NO_IRQ)
        r["sample"] = OBSERVERS[r["observer"]]
        r["tap"] = interval(r, "tap", "release")
        r["release_from_edge"] = interval(r, "release", "edge")
        r["ri_bank"] = (r["ri_before"] >> 16) & 1
        r["events"] = events(r)
        if r["observer"] in (PRE_HALT, PRE_MARKER):
            r["schedule"] = "before_release"
        elif r["target"] & GATE:
            r["schedule"] = "count_gate"
        else:
            r["schedule"] = "cpu_nops"
        r["requested_age"] = r["target"] & 0xff
        rows.append(r)
        if not r["flags"]:
            for event in r["events"]:
                groups[(r["program"], r["visit"], r["phase"], r["irq_on_break"], event)].append(r)
    edges = {key: edge(taps, lambda r: r["events"][key[-1]]) for key, taps in groups.items()}
    p["edges"] = [dict(cohort=key, **result) for key, result in edges.items()]
    p["contrasts"] = list(contrasts(edges))
    return p


def contrasts(edges):
    for key, measured in edges.items():
        program, visit, phase, irq, event = key
        control = ("first", visit, phase, irq, event)
        if key == control or program == "sham" or control not in edges:
            continue
        baseline = edges[control]
        if None in (*measured["window"], *baseline["window"]):
            continue
        paired = all(intersection(a["release_from_edge"], b["release_from_edge"])
                     for a in (measured["clear"], measured["set"])
                     for b in (baseline["clear"], baseline["set"]))
        yield dict(cohort=key, control=control, overlap_release=paired,
                   delta=difference(measured["window"], baseline["window"]))


def check(p):
    require(not p["failed"], f"RPE1 guest flags {p['failed']:#x}")
    expected = [(PRE_HALT, 224, True), (PRE_MARKER, 224, True)]
    expected += [(MARKER, n, True) for n in MARKER_TAPS]
    expected += [(observer, n, enabled) for observer in (STATUS, IRQ) for enabled in (True, False)
                 for n in COMPLETION_TAPS]
    actual = defaultdict(list)
    for r in p["rows"]:
        require(not r["flags"], f"Failed visit {r['key']:#x}/{r['observer']}/{r['target']}")
        actual[r["program"], r["visit"], r["phase"]].append((r["observer"], r["target"], r["irq_on_break"]))
    require(len(actual) == len(FORMS) * 2 * 4, "RPE1 cohorts missing")
    for key, taps in actual.items():
        require(taps == (expected if not key[1] else expected[::-1]), f"RPE1 schedule at {key}")
    require((p["cpu"], p["release"], p["tap"], p["imem"], p["body"], p["break_pc"],
             p["same_page"], p["other_page"], p["local"]) ==
            (0x801A8000, 0x801A8150, 0x801A8284, 0x520, 0x52C, 0x544, 0x544, 0x584, 0x170),
            "RPE1 sampler and worker placement")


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
