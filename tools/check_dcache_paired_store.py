#!/usr/bin/env python3
"""Decode WPS1 paired word stores, ordered suffixes and reciprocal contrasts."""

import argparse
import json
from itertools import combinations
from pathlib import Path
from struct import Struct


HEADER = Struct(">34I")
ROW = Struct(">42I")
MAGIC = 0x57505331
STATES = ("warm", "near-dirty", "far-dirty", "near-clean")
BASE_FIELDS = """
magic version full complete expected flags stride elapsed target near far code loop_pc stack_top scan scan_hash
""".split()
ROW_FIELDS = """
visit cell state aa3 forward flags vi_control h_start ri_before ri_after mi_before mi_after
eviction_errors data_errors first_backing final_victim lines age anchor pre_state witness
pre_errors pre_first pre_last prime previous beam edge_lo edge_hi open close sync ordered word
end_lo end_beam end_hi post_errors post_first post_last retain_lo retain_hi
""".split()


def ticks(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def signed(value):
    return value - 0x100000000 if value & 0x80000000 else value


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated WPS1 header")
    words = HEADER.unpack_from(data)
    packet = dict(zip(BASE_FIELDS, words[:16], strict=True))
    if ((packet["magic"], packet["version"], packet["stride"]) != (MAGIC, 1, ROW.size)
            or packet["full"] not in (0, 1) or packet["complete"] > 76
            or len(data) != HEADER.size + packet["complete"] * ROW.size):
        raise ValueError("invalid WPS1 packet header or length")
    packet["vi"] = words[16:30]
    packet["grade"] = dict(zip(("kind", "value", "lower", "upper"), words[30:], strict=True))
    if packet["grade"]["kind"] in (3, 8):
        for name in ("value", "lower", "upper"):
            packet["grade"][name] = signed(packet["grade"][name])
    packet["rows"] = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        if (row["visit"] > 1 or row["cell"] > 18 or row["state"] >= len(STATES)
                or row["aa3"] > 1 or row["forward"] > 1 or row["lines"] not in (0, 64, 256, 512, 1024)):
            raise ValueError("invalid WPS1 treatment")
        row["phase"] = [ticks(row["open"], row["edge_hi"]), ticks(row["open"], row["edge_lo"])]
        row["issue"] = ticks(row["close"], row["open"])
        row["sync_ticks"] = ticks(row["sync"], row["close"])
        row["read_ticks"] = ticks(row["ordered"], row["sync"])
        row["suffix"] = ticks(row["ordered"], row["close"])
        packet["rows"].append(row)
    return packet


def intersection(*windows):
    lo = max(w[0] for w in windows)
    hi = min(w[1] for w in windows)
    return [lo, hi] if lo <= hi else None


def contrast(forward, reverse):
    return dict(
        phase=intersection(forward["phase"], reverse["phase"]),
        beam=[reverse["beam"], forward["beam"]],
        ri=[reverse["ri_before"], forward["ri_before"]],
        issue=[reverse["issue"], forward["issue"]],
        issue_signed=forward["issue"] - reverse["issue"],
        sync_signed=forward["sync_ticks"] - reverse["sync_ticks"],
        ordered_read_signed=forward["read_ticks"] - reverse["read_ticks"],
        suffix_signed=forward["suffix"] - reverse["suffix"],
    )


def summarize(packet, reference=None):
    cells = {}
    groups = {}
    for row in packet["rows"]:
        cells.setdefault((row["visit"], row["cell"]), {})[row["forward"]] = row
    for (visit, cell), arms in cells.items():
        if len(arms) != 2 or any(r["flags"] for r in arms.values()):
            continue
        forward, reverse = arms[1], arms[0]
        key = (visit, STATES[forward["state"]], forward["aa3"], forward["lines"])
        groups[key] = contrast(forward, reverse)
    increments = {}
    for (a, left), (b, right) in combinations(sorted(groups.items()), 2):
        if a[:3] != b[:3]:
            continue
        lo, hi = a[3], b[3]
        increments[f"{a[0]}/{a[1]}/aa{3*a[2]}/{lo}-{hi}"] = dict(
            phase=intersection(left["phase"], right["phase"]) if left["phase"] and right["phase"] else None,
            reverse=right["issue"][0] - left["issue"][0],
            forward=right["issue"][1] - left["issue"][1],
            order_change=right["issue_signed"] - left["issue_signed"],
        )
    values = {"/".join(map(str, key)): row for key, row in groups.items()}
    result = dict({k: v for k, v in packet.items() if k != "rows"},
                  forward_minus_reverse=values, length_increments=increments)
    if reference is not None:
        old = summarize(reference)["forward_minus_reverse"]
        result["reference_contrasts"] = {
            key: dict(phase=intersection(value["phase"], old[key]["phase"]),
                      issue_signed=value["issue_signed"] - old[key]["issue_signed"],
                      absolute=[a - b for a, b in zip(value["issue"], old[key]["issue"], strict=True)])
            for key, value in values.items() if key in old and value["phase"] and old[key]["phase"]
        }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        other = decode(args.reference.read_bytes()) if args.reference else None
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(packet, other) if args.summary or other else packet, indent=2))
    expected = 76 if packet["full"] else 12
    if (args.check or args.check_timing) and (packet["complete"], packet["expected"], packet["flags"]) != (expected, expected, 0):
        parser.exit(1, f"WPS1 flags {packet['flags']:#x}, completed {packet['complete']}/{expected}\n")
    if args.check_timing:
        g = packet["grade"]
        if g["kind"] != 8 or not g["lower"] <= g["value"] <= g["upper"]:
            parser.exit(1, f"WPS1 timing result {g}\n")


if __name__ == "__main__":
    main()
