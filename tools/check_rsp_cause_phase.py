#!/usr/bin/env python3
"""Decode SCP1 phase-paired SP retirement and CPU Cause observations."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rsp_irq_publication import ACTIONS, GUARD, NEW, POST_OLD, signed, delta

HEADER_FIELDS = (
    "magic version count completed flags stride cpu_entry release_pc sample_pc adjacent_pc spaced_pc "
    "rsp_entry rsp_marker rsp_stop local post h v control beam beam_check mask cpu_status peer peer_ack peer_cause_ack"
).split()
ROW_FIELDS = (
    "visit age phase observer action flags anchor release_lo release_hi tap_lo tap_hi value consumed "
    "ri_before ri_after status_before mi_before cause_before dram_before length_before current_before "
    "dpc_status_before status pc tag successor guard dram length current dpc_status mi cause ack cause_ack status_ack"
).split()
HEADER = struct.Struct(">4s25I")
ROW = struct.Struct(">36I")
AGES = (176, 184, 188, 190, 192, 194, 198, 216)
PHASES = range(6)
OBSERVERS = ("mi", "adjacent", "spaced", "status")
IP2 = 0x400


def matrix():
    visits = [(age, phase, observer, action)
              for age in AGES for phase in PHASES for observer in OBSERVERS for action in ACTIONS]
    return [(0, *cell) for cell in visits] + [(1, *cell) for cell in reversed(visits)]


def edge_samples(row, peer):
    observer = row["observer"]
    if observer == "mi":
        yield "mi_sp", bool(row["value"] & 1)
    elif observer == "status":
        yield "halt", bool(row["value"] & 1)
    elif not peer:
        yield observer + "_raw", bool(row["value"] & IP2)
        yield observer + "_used", bool(row["consumed"] & IP2)


def edge_ranges(rows, peer):
    groups = defaultdict(lambda: [[], []])
    for row in rows:
        # Dry arms still produce HALT, with raw line and Cause controls
        # remaining available in their individual records.
        for event, asserted in edge_samples(row, peer):
            groups[row["visit"], row["phase"], row["action"], event][asserted].append(row)
    edges = {}
    for (visit, phase, action, event), (negative, positive) in groups.items():
        lo = max(negative, key=lambda r: r["tap_from_release"][0], default=None)
        hi = min(positive, key=lambda r: r["tap_from_release"][1], default=None)
        interval = [lo["tap_from_release"][0], hi["tap_from_release"][1]] if lo and hi else None
        conflict = bool(interval and interval[0] > interval[1])
        edges[visit, phase, action, event] = dict(
            visit=visit, phase=phase, action=action, event=event, negative=len(negative), positive=len(positive),
            last_negative=lo, first_positive=hi, interval=None if conflict else interval, conflict=conflict,
        )
    return edges


def contrasts(edges, peer):
    for visit in (0, 1):
        for phase in PHASES:
            for action in ("halt_irq", "break_irq"):
                pairs = [("mi_sp", "halt")]
                if not peer:
                    pairs += [(c, "mi_sp") for c in ("adjacent_raw", "spaced_raw", "adjacent_used", "spaced_used")]
                    pairs += [("adjacent_raw", "spaced_raw"), ("adjacent_used", "spaced_used"),
                              ("adjacent_used", "adjacent_raw"), ("spaced_used", "spaced_raw")]
                for left, right in pairs:
                    a = edges[visit, phase, action, left]
                    b = edges[visit, phase, action, right]
                    if a["interval"] and b["interval"]:
                        interval = delta(a["interval"], b["interval"])
                        yield dict(visit=visit, phase=phase, action=action, left=left, right=right,
                                   interval=interval, includes_zero=interval[0] <= 0 <= interval[1])


def pair_apertures(rows):
    groups = defaultdict(dict)
    for row in rows:
        key = tuple(row[name] for name in ("visit", "age", "phase", "action"))
        groups[key][row["observer"]] = row

    def intersect(a, b):
        lo, hi = max(a[0], b[0]), min(a[1], b[1])
        return [lo, hi] if lo <= hi else None

    for (visit, age, phase, action), group in groups.items():
        for left, right in (("adjacent", "spaced"), ("adjacent", "mi"), ("spaced", "mi")):
            if left not in group or right not in group:
                continue
            a, b = group[left], group[right]
            yield dict(visit=visit, age=age, phase=phase, action=action, left=left, right=right,
                       sequences=[a["sequence"], b["sequence"]],
                       release_overlap=intersect(a["release_from_anchor"], b["release_from_anchor"]),
                       tap_overlap=intersect(a["tap_from_anchor"], b["tap_from_anchor"]),
                       opening_difference=a["tap_from_anchor"][0] - b["tap_from_anchor"][0],
                       raw=[a["value"], b["value"]], consumed=[a["consumed"], b["consumed"]])


def decode(raw):
    magic, version = struct.unpack_from(">4sI", raw)
    if magic != b"SCP1" or version not in (1, 2):
        raise ValueError("Expected SCP1")
    header = HEADER
    fields = HEADER_FIELDS
    if version == 1:
        header = struct.Struct(">4s24I")
        fields = [name for name in fields if name != "beam_check"]
    hdr = dict(zip(fields, header.unpack_from(raw), strict=True))
    if (hdr["count"], hdr["stride"]) != (len(matrix()), ROW.size):
        raise ValueError("Unexpected SCP1 row layout")
    if hdr["completed"] > hdr["count"] or len(raw) != header.size + hdr["completed"] * ROW.size:
        raise ValueError("Incomplete row or invalid SCP1 length")
    hdr["magic"] = "SCP1"
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[header.size:])):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        row["sequence"] = i
        row["observer"] = OBSERVERS[row["observer"]]
        row["action"] = ACTIONS[row["action"]]
        row["tap_from_release"] = [signed(row["tap_lo"], row["release_hi"]),
                                   signed(row["tap_hi"], row["release_lo"])]
        row["release_from_anchor"] = [signed(row["release_lo"], row["anchor"]),
                                      signed(row["release_hi"], row["anchor"])]
        row["tap_from_anchor"] = [signed(row["tap_lo"], row["anchor"]), signed(row["tap_hi"], row["anchor"])]
        rows.append(row)
    edges = edge_ranges(rows, hdr["peer"])
    # A shorter packet still exports its recorded prefix for diagnostics.
    paired = list(contrasts(edges, hdr["peer"])) if hdr["completed"] == hdr["count"] else []
    return dict(**hdr, sha256=sha256(raw).hexdigest(), rows=rows, edges=list(edges.values()), signed=paired, aperture_pairs=list(pair_apertures(rows)))


def check(report):
    if report["flags"] or report["completed"] != report["count"]:
        bad = [(r["sequence"], r["flags"], r["release_from_anchor"], r["tap_from_release"])
               for r in report["rows"] if r["flags"]]
        raise ValueError(f"SCP1 incomplete or flagged ({report['completed']}, {report['flags']:#x}) {bad[:12]}")
    code, release, sample = (report[k] for k in ("cpu_entry", "release_pc", "sample_pc"))
    peer = report["peer"]
    if (code != 0x80216000 or not code < release < sample < code + 0xC00 or sample % 32 != 4
            or (report["adjacent_pc"], report["spaced_pc"]) != (sample + 4, sample + 8)
            or tuple(report[k] for k in ("rsp_entry", "rsp_marker", "rsp_stop", "local", "post"))
            != (0x100, 0x4C4, 0x4D4, 0x100, 0x104) or report["h"] or report["v"] != 0x03FF0000
            or report["control"] & 3 or (not peer and report["beam"]) or report["cpu_status"] & 7
            or report.get("beam_check", report["beam"]) != report["beam"]
            or peer not in (0, 8) or report["mask"] != (1 | peer)
            or report["peer_ack"] & 9 or report["peer_cause_ack"] & IP2):
        raise ValueError("Invalid SCP1 setup or placement")
    for row, key in zip(report["rows"], matrix(), strict=True):
        action = row["action"]
        irq = action.endswith("_irq")
        brk = action.startswith("break")
        armed = 0x40 if action == "break_irq" else 0
        expected = 0x81 | armed | (2 if brk else 0)
        retired = not brk and row["pc"] == report["rsp_stop"] + 8
        successor = (0x12 if irq else 2) if retired else POST_OLD
        base_cause = IP2 if peer else 0
        if (tuple(row[k] for k in ("visit", "age", "phase", "observer", "action")) != key or row["flags"]
                or not 0 < signed(row["release_hi"], row["release_lo"]) <= 128
                or not 0 < signed(row["tap_hi"], row["tap_lo"]) <= 128
                or row["status_before"] & 0xEF != (1 | armed)
                or row["status"] & 0xEF != expected or row["status"] != row["status_ack"]
                or (row["pc"] != report["rsp_stop"] + 4 and not retired)
                or row["tag"] != NEW or row["guard"] != GUARD or row["successor"] != successor
                or row["dram"] != row["dram_before"] or row["length"] != row["length_before"]
                or row["current"] != row["current_before"]
                or (row["dpc_status"] | row["dpc_status_before"]) & 0x740
                or row["mi_before"] & 0x29 != peer or row["cause_before"] & IP2 != base_cause
                or row["mi"] & 0x29 != (peer | irq) or row["cause"] & IP2 != (IP2 if irq else base_cause)
                or row["ack"] & 9 != peer or row["cause_ack"] & IP2 != base_cause):
            raise ValueError(f"SCP1 guard mismatch at row {row['sequence']}")
        if row["observer"] in ("adjacent", "spaced"):
            if row["consumed"] not in (0, IP2):
                raise ValueError(f"SCP1 invalid IP2 consumer at row {row['sequence']}")
            if (not irq or peer) and (row["value"] & IP2 != base_cause or row["consumed"] != base_cause):
                raise ValueError(f"SCP1 unexpected dry/held Cause result at row {row['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, KeyError, OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
