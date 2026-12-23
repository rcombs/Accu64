#!/usr/bin/env python3
"""Decode the VAP1 packet from Accu64 RUN 810 00000001."""

import argparse
import json
import struct
from pathlib import Path


HEADER = struct.Struct(">8I")
VISIT = struct.Struct(">17I")
FIELDS = (
    "coordinate", "order", "arm", "line", "delay", "failed",
    "beam_lo", "beam_hi", "beam_before", "beam_after",
    "refresh_lo", "refresh_hi", "gate", "open", "elapsed", "ai_pre", "ai_post",
)


def age(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def interval(stamp, lo, hi):
    return [age(stamp, hi), age(stamp, lo)]


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def comparison(control, treatment):
    return {
        "coordinate": control["coordinate"],
        "control_order": control["order"], "treatment_order": treatment["order"],
        "control": control["elapsed"], "treatment": treatment["elapsed"],
        "delta": treatment["elapsed"] - control["elapsed"],
        **{f"matched_{phase}": overlaps(control[phase], treatment[phase])
           for phase in ("gate_refresh", "open_refresh", "open_beam")},
    }


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short VAP1 header")
    magic, version, count, failure, refresh, ring, audio, scanout = HEADER.unpack_from(data)
    if (magic, version) != (0x56415031, 1):
        raise ValueError("expected VAP1 version 1")
    if count > 64 or len(data) != HEADER.size + count * VISIT.size:
        raise ValueError("invalid VAP1 visit count or packet size")
    visits = []
    pairs = []
    phase_pairs = []
    errors = []
    for index, words in enumerate(VISIT.iter_unpack(data[HEADER.size:])):
        visit = dict(zip(FIELDS, words))
        coordinate, order, arm = words[:3]
        expected_order = index // 2 % 2
        if (coordinate, order, arm) != (index // 4, expected_order, expected_order ^ (index % 2)):
            raise ValueError(f"unexpected reciprocal visit order at index {index}")
        delay = coordinate if coordinate < 8 else ((coordinate - 8) * 293 + 17) % 2048
        if visit["line"] != 80 + coordinate * 16 or visit["delay"] != delay:
            raise ValueError(f"unexpected grid coordinate {coordinate}")
        visits.append(visit)
        if visit["failed"]:
            errors.append(f"visit {index}: guest guard 0x{visit['failed']:x}")
            continue
        for output, stamp, edge in (
            ("open_beam", "open", "beam"),
            ("open_refresh", "open", "refresh"),
            ("gate_refresh", "gate", "refresh"),
        ):
            visit[output] = interval(visit[stamp], visit[f"{edge}_lo"], visit[f"{edge}_hi"])
        visit["gate_to_open"] = age(visit["open"], visit["gate"])
        if not 128 <= visit["gate_refresh"][0] < 144:
            errors.append(f"visit {index}: missed RI-relative gate")
        if visit["beam_before"] & 0x3FE != visit["line"]:
            errors.append(f"visit {index}: missed VI line")
        if any(bool(visit[field] & 0x40000000) != bool(arm) for field in ("ai_pre", "ai_post")):
            errors.append(f"visit {index}: AI busy guard")
        if index % 2 and not visits[-2]["failed"]:
            control, treatment = sorted(visits[-2:], key=lambda row: row["arm"])
            pair = comparison(control, treatment)
            if not pair["matched_gate_refresh"]:
                errors.append(f"coordinate {coordinate} order {order}: unmatched RI gates")
            pairs.append(pair)
        if index % 4 == 3:
            group = [row for row in visits[-4:] if not row["failed"]]
            for control in (row for row in group if row["arm"] == 0):
                for treatment in (row for row in group if row["arm"] == 1):
                    pair = comparison(control, treatment)
                    if pair["matched_open_refresh"] and pair["matched_open_beam"]:
                        phase_pairs.append(pair)
    if failure:
        errors.append(f"guest failure 0x{failure:x}")
    if count != 64:
        errors.append(f"incomplete grid ({count}/64 visits)")
    return {
        "refresh": refresh, "ring": ring, "audio": audio, "scanout": scanout,
        "visits": visits, "pairs": pairs, "phase_pairs": phase_pairs, "errors": errors,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="retain raw stamps and full brackets")
    parser.add_argument("--check", action="store_true", help="fail on missing visits or guard errors")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print("coord control-order treatment-order control treatment delta RI-gate RI-open beam-open")
        for pair in report["pairs"]:
            print(*pair.values())
        print(f"{len(report['phase_pairs'])} pairs with overlapping RI and VI opening brackets")
        for error in report["errors"]:
            print(error)
    return int(args.check and bool(report["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
