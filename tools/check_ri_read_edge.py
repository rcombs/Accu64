#!/usr/bin/env python3
"""Report RI read timing, observed BANK intervals, and later confirmation cuts."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

MASK = (1 << 32) - 1
BANK = 0x10000
ROWS, EDGE_COUNT, SHOT_COUNT = 120, 96, 84
SOURCES = ("resident", "refresh-one", "refresh-two", "select-one", "select-two")
HEADER = """
    magic version count complete flags stride elapsed code body poll_lw shot_lw live seed
    refresh select refresh_after select_after busy_before busy_after normal_h other_h leap
    quiet_vi saved_h saved_leap restored_h restored_leap edge0 edge1 shots shot_stride edge_stride
""".split()


def distance(a, b):
    return (a - b) & MASK


def bank(word):
    return int(bool(word & BANK))


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["raw_magic"]) != (1588, 0, "RRE1"):
            raise ValueError("expected the RI read-edge mailbox")
    if len(raw) != 128 + ROWS * 144 + 2 * EDGE_COUNT * 44 + SHOT_COUNT * 88 or raw[:4] != b"RRE1":
        raise ValueError("unsupported RRE1 packet length or magic")
    pos = 0

    def read(n):
        nonlocal pos
        result = struct.unpack_from(f">{n}I", raw, pos)
        pos += n * 4
        return result

    def edge():
        reads = [read(3) for _ in range(3)]
        captured, tag = read(2)
        return {"reads": reads, "captured": captured, "tag": tag}

    header = dict(zip(HEADER, read(len(HEADER))))
    if header["version"] not in (1, 2) or (header["count"], header["stride"], header["edge_stride"], header["shot_stride"]) != (
        ROWS, 144, 44, 88
    ) or any(header[k] > limit for k, limit in (("complete", ROWS), ("edge0", EDGE_COUNT),
                                                ("edge1", EDGE_COUNT), ("shots", SHOT_COUNT))):
        raise ValueError("invalid RRE1 packet header")
    rows = []
    for i in range(ROWS):
        row = dict(zip(("pass", "source", "adjacent", "half", "phase", "clocks", "flags"), read(7)))
        row["addresses"] = read(2)
        phase, row["target_age"] = read(2)
        row["target_half"] = phase & 1 if header["version"] == 2 else phase
        if header["version"] == 2:
            row["target_phase"] = phase
        row["stamp"] = read(6)
        row["words"] = read(2)
        row["and"] = read(2)
        row["edge"] = read(2)
        row["anchored"], = read(1)
        row["tag_pre"], row["tag_post"] = read(4), read(4)
        row["d_pre"], row["d_post"] = read(2)
        row["saved_tags"] = read(2)
        if i >= header["complete"]:
            continue
        row["device"] = SOURCES[row["source"]]
        row["anchor_width"] = distance(row["edge"][1], row["edge"][0])
        row["age"] = [distance(row["stamp"][2], mark) for mark in row["edge"][::-1]]
        rows.append(row)
    edges = []
    for key in ("edge0", "edge1"):
        edges.append([edge() for _ in range(EDGE_COUNT)][:header[key]])
    shots = []
    for i in range(SHOT_COUNT):
        port, gate = read(2)
        stimulus, confirmed = read(3), read(3)
        sham, visit, slot = read(3)
        anchor = edge()
        if i < header["shots"]:
            shots.append(dict(port=port, gate=gate, stimulus=stimulus, confirmed=confirmed,
                              sham=sham, visit=visit, slot=slot, anchor=anchor))
    return header, rows, edges, shots


def histogram(values):
    return dict(sorted(Counter(values).items()))


def range_summary(values):
    values = list(values)
    return [min(values), max(values), len(values)] if values else []


def common_aperture(a, b):
    return (a["half"], a["phase"]) == (b["half"], b["phase"]) and max(
        a["age"][0], b["age"][0]) <= min(a["age"][1], b["age"][1])


def summarize(header, rows, edges, shots):
    report = dict(elapsed_ms=header["elapsed"] / 46875)
    service = {}
    for mode, device in enumerate(SOURCES):
        for dep in (0, 1):
            cell = [row for row in rows if (row["source"], row["adjacent"]) == (mode, dep)]
            service[f"{device}/{dep}"] = histogram(row["clocks"] for row in cell)
    report["body_cpu_clocks"] = service
    report["sru_poll_width_count"] = histogram(row["anchor_width"] for row in rows if row["anchored"])

    dependency, service_deltas = {}, {}
    for mode, device in enumerate(SOURCES):
        c = [r for r in rows if r["source"] == mode and not r["flags"]]
        ref = [r for r in rows if r["source"] == (0 if mode in (1, 3) else mode - 1) and not r["flags"]]
        dependency[device] = {}
        for half in (0, 1):
            by_phase = defaultdict(list)
            for a in c:
                if not a["adjacent"] or a["half"] != half:
                    continue
                for b in c:
                    if not b["adjacent"] and common_aperture(a, b):
                        by_phase[a["phase"]].append(a["clocks"] - b["clocks"])
            dependency[device][half] = {phase: range_summary(v) for phase, v in sorted(by_phase.items())}
        if mode:
            service_deltas[device] = {
                dep: range_summary(a["clocks"] - b["clocks"] for a in c for b in ref
                                   if a["adjacent"] == b["adjacent"] == dep and common_aperture(a, b))
                for dep in (0, 1)
            }
    report["load_use_cpu_clocks_by_half_and_common_phase"] = dependency
    report["one_replacement_service_delta_cpu_clocks"] = service_deltas

    report["poll"] = []
    for h, group in zip((header["normal_h"], header["other_h"]), edges):
        valid = [item for item in group if item["captured"]]
        pairs, history, same_direction = defaultdict(list), defaultdict(list), defaultdict(list)
        for row in valid:
            for a, b in zip(row["reads"], row["reads"][1:]):
                pairs[f"{bank(a[1])}{bank(b[1])}"].append(distance(b[2], a[0]))
        for a, b in zip(valid, valid[1:]):
            prev, current = a["reads"], b["reads"]
            name = f"{bank(prev[2][1])}{bank(current[2][1])}"
            history[name].append([distance(current[1][0], prev[2][2]),
                                  distance(current[2][2], prev[1][0])])
        for a, b in zip(valid, valid[2:]):
            prev, current = a["reads"], b["reads"]
            name = "rising" if bank(current[2][1]) else "falling"
            same_direction[name].append([distance(current[1][0], prev[2][2]),
                                         distance(current[2][2], prev[1][0])])
        report["poll"].append(dict(h_sync=h, width_count={k:histogram(v) for k,v in pairs.items()},
                                   opposite_edges=dict(history), same_direction_edges=dict(same_direction)))

    # Match realized gates and the direction learned from the anchor. The
    # confirmation is observed once in a separate bracket after each stimulus.
    paired_shots, shot_summary = [], defaultdict(list)
    for entry in shots:
        anchor = entry["anchor"]["reads"]
        entry["direction"] = bank(anchor[2][1])
        entry["opening"] = [distance(entry["stimulus"][0], anchor[2][2]),
                            distance(entry["stimulus"][0], anchor[1][0])]
        entry["changed"] = bank(entry["confirmed"][1]) != entry["direction"]
        shot_summary[(entry["slot"], entry["sham"], entry["direction"])].append(entry["changed"])
    for load in shots:
        if load["sham"]:
            continue
        controls = [s for s in shots if s["sham"] and (s["slot"], s["direction"]) == (load["slot"], load["direction"])
                    and max(s["opening"][0], load["opening"][0]) <= min(s["opening"][1], load["opening"][1])]
        if controls:
            control = min(controls, key=lambda row: abs(row["visit"] - load["visit"]))
            paired_shots.append([load["slot"], load["visit"], control["visit"], load["direction"],
                                 load["changed"], control["changed"]])
    report["shot_counts"] = [dict(slot=slot, sham=sham, reference_bank=direction, changed=sum(v), total=len(v))
                             for (slot, sham, direction), v in sorted(shot_summary.items())]
    report["phase_matched_shots"] = paired_shots
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete guest witnesses")
    parser.add_argument("--rows", action="store_true", help="print raw rows, including all RI brackets")
    args = parser.parse_args()
    header, rows, edges, shots = decode(args.packet.read_bytes())
    report = dict(header=header, summary=summarize(header, rows, edges, shots))
    if args.rows:
        report.update(rows=rows, edges=edges, shots=shots)
    print(json.dumps(report, indent=2))
    if args.check and (header["flags"] or header["complete"] != ROWS or header["edge0"] != EDGE_COUNT or
                       header["edge1"] != EDGE_COUNT or header["shots"] != SHOT_COUNT):
        raise SystemExit("incomplete or failed RRE1 witnesses")


if __name__ == "__main__":
    main()
