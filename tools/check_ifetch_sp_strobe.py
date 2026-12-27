#!/usr/bin/env python3
"""Decode #1457 SCA1 BANK fits, Count taps and reciprocal residuals."""
import argparse
import json
import struct
from collections import Counter, defaultdict
from pathlib import Path

MAGIC = b"SCA1"
HEADER = struct.Struct(">29I")
ROWS = {1: struct.Struct(">52I"), 2: struct.Struct(">53I")}


def delta(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def decode(path):
    data = path.read_bytes()
    header = HEADER.unpack_from(data)
    row_layout = ROWS.get(header[1])
    if data[:4] != MAGIC or row_layout is None or header[3] != row_layout.size:
        raise ValueError(f"{path}: not a supported SCA1 packet")
    profile, expected, completed, flags, origin = header[2:3] + header[4:8]
    if len(data) != HEADER.size + completed * row_layout.size:
        raise ValueError(f"{path}: bad packet size")
    rows = []
    for i, w in enumerate(row_layout.iter_unpack(data[HEADER.size:])):
        phase = w[1]
        count, arm, errors, clocks = w[3:7]
        cadence, base_phase, lead, ordinals = w[42:46]
        slots = [0, *((ordinals >> shift) & 255 for shift in (24, 16, 8, 0))]
        opening, closing = list(w[7:10]), list(w[10:13])
        age = [delta(opening[2], w[14]), delta(opening[2], w[13])] if w[24] else None
        estimate = 632 + 210 * count + (3 * count if arm == 2 else 0) + (0, 2, 1)[phase % 3]
        high = phase == 0 or phase >= 4
        body_expected = 120 + 105 * count + (((3 * count if arm == 2 else 0) + high) >> 1)
        rows.append({
            "index": i, "pc": w[0], "phase": phase, "source": w[2], "length": count,
            "arm": "store" if arm == 2 else "alu", "errors": errors, "clocks": clocks,
            "cadence": cadence, "h_sync": header[8 + cadence], "base_phase": base_phase,
            "lead_clocks": lead, "opening": opening, "closing": closing,
            "opening_half": delta(opening[1], opening[0]) - 1,
            "closing_half": delta(closing[1], closing[0]) - 1,
            "launch_bank": list(w[13:15]), "launch_ri": list(w[15:17]), "age": age,
            "entry": w[20], "terminal": w[25], "drain": w[21], "checksum": w[22],
            "vi_control": w[23], "done": w[24], "sp": list(w[26:28]), "pi": list(w[28:30]),
            "pre_edges": [list(w[k:k + 3]) for k in (30, 33, 36)],
            "held_edge": list(w[39:42]), "ordinals": slots, "period_q8": list(w[46:48]),
            "cause": list(w[48:50]), "mi": list(w[50:52]),
            "padding_scored": bool(w[52]) if header[1] >= 2 else None,
            "residual_cpu_clocks": clocks - estimate if w[24] else None,
            "body_residual_count": delta(w[25], w[20]) - body_expected if w[24] else None,
        })
    return {
        "profile": profile, "expected": expected, "completed": completed, "flags": flags,
        "origin": origin, "h_sync": list(header[8:10]), "leap": list(header[10:12]),
        "v_start": header[12], "vi_control": header[13], "ri": list(header[16:18]),
        "busy": list(header[18:20]), "status": list(header[20:22]), "compare": list(header[22:24]),
        "elapsed_count": header[24], "horizontal_before": list(header[25:27]),
        "horizontal_after": list(header[27:29]), "rows": rows,
    }


def group(row):
    return row["cadence"], row["base_phase"], row["lead_clocks"], row["arm"]


def compare(forward, reverse):
    def identify(row):
        return (*group(row), row["length"])

    a = {identify(r): r for r in forward["rows"] if not r["errors"] and r["age"]}
    b = {identify(r): r for r in reverse["rows"] if not r["errors"] and r["age"]}
    orders = []
    for key in sorted(a.keys() & b.keys()):
        first, second = a[key], b[key]
        if first["phase"] != second["phase"] or not overlap(first["age"], second["age"]):
            continue
        orders.append({
            "key": key, "phase": first["phase"], "forward_age": first["age"], "reverse_age": second["age"],
            "forward_residual": first["residual_cpu_clocks"], "reverse_residual": second["residual_cpu_clocks"],
            "reverse_minus_forward": second["clocks"] - first["clocks"],
            "forward_body_residual": first["body_residual_count"], "reverse_body_residual": second["body_residual_count"],
        })
    return orders


def prefixes(packet):
    cells = defaultdict(list)
    for r in packet["rows"]:
        if r["arm"] == "alu" and not r["errors"] and r["age"]:
            cells[group(r)].append(r)
    found = []
    for key, rows in sorted(cells.items()):
        rows.sort(key=lambda row: row["length"])
        for earlier, later in zip(rows, rows[1:]):
            if not earlier["residual_cpu_clocks"] and later["residual_cpu_clocks"] > 0 and overlap(earlier["age"], later["age"]):
                found.append({
                    "key": key, "phase": later["phase"], "length": [earlier["length"], later["length"]],
                    "residual_cpu_clocks": later["residual_cpu_clocks"],
                    "body_residual_count": later["body_residual_count"],
                    "age": [earlier["age"], later["age"]],
                })
                break
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packets = {str(path): decode(path) for path in args.packets}
    order = compare(*packets.values()) if len(packets) == 2 else []
    if args.json:
        print(json.dumps({"packets": packets, "reciprocal": order,
                          "prefixes": {key: prefixes(p) for key, p in packets.items()}}, indent=2))
    else:
        for path, p in packets.items():
            print(path, f"{p['completed']}/{p['expected']}", "flags", hex(p["flags"]),
                  "errors", dict(Counter(hex(r["errors"]) for r in p["rows"])))
            cells = defaultdict(Counter)
            for r in p["rows"]:
                if not r["errors"]:
                    cells[(r["cadence"], r["arm"], r["length"])][r["residual_cpu_clocks"]] += 1
            for cell, samples in sorted(cells.items()):
                print(cell, dict(sorted(samples.items())))
        if order:
            print("reciprocal pairs", len(order), dict(Counter(r["reverse_minus_forward"] for r in order)))
    return int(args.check and any(p["flags"] or p["completed"] != p["expected"] or
                                  any(r["errors"] for r in p["rows"]) for p in packets.values()))


if __name__ == "__main__":
    raise SystemExit(main())
