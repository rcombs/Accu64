#!/usr/bin/env python3
"""Decode VGC1 and compare signed timing only at shared beam openings."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_vi_h_start_edge import decode_fields, delta, intersection, relative, sample

HEADER = struct.Struct(">26I")
ROW = struct.Struct(">120I")
MODES = ("hold_open", "close", "hold_closed")
BODIES = ("ring64", "dependent8", "paced48", *(f"prefix{n}" for n in range(2, 8)))
ARMS = len(MODES) * len(BODIES)
H_VISIBLE = 0x006C02EC


def decode(raw):
    (_, stride, total, complete, failed, ring, origin, code, write_pc, long_pc,
     *rest) = HEADER.unpack_from(raw)
    vi, paced_pc, dependent_pc = rest[:14], *rest[14:]
    if (raw[:4] != b"VGC1" or stride != ROW.size or total != 2 * ARMS
            or complete > total or len(raw) != HEADER.size + total * stride
            or (ring, origin, code, write_pc, long_pc) != (0x1A2000, 0x1A4400, 0x801A2C00, 0x801A2D3C, 0x801A2DF0)
            or not 0x801A3600 <= dependent_pc < paced_pc < 0x801A3A00):
        raise ValueError("Unexpected VGC1 layout or size")
    if complete and (vi[0], vi[1], vi[2], vi[3], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13]) != (
            0x13016, origin, 320, 1023, 525, 3093, 0x0C150C15, 0, 0x002501FF, 0x1C0, 0x400):
        raise ValueError("Unexpected VGC1 video settings")

    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, phase, tap, mode, flags, initial, last, ri_before, ri_after = w[:9]
        ordinal = i if i < ARMS else total - 1 - i
        body, expected_mode = divmod(ordinal, len(MODES))
        if (visit, phase, tap, mode, w[98]) != (i // ARMS, 2, 0, expected_mode, body):
            raise ValueError(f"Unexpected VGC1 visit order at {i}")
        s, prep = w[9:42], w[42:75]
        row = dict(visit=visit, mode=MODES[mode], body=BODIES[body], flags=flags, line=384,
                   initial=initial, final_h_start=last, ri=[ri_before, ri_after],
                   **sample(s), preparation=sample(prep), landmark=w[99],
                   cuts=[list(w[j:j + 2]) for j in range(100, 116, 2)])
        decode_fields(row, w[75:98], 1, 0, False)
        rows.append(row)
        if flags:
            continue
        first_h = H_VISIBLE if mode < 2 else 0
        last_h = H_VISIBLE if mode == 0 else 0
        base = 0xA0000000 | ring
        if (s[:6] != (384, last_h, 2420, 1632, 2 | (body == 0), base)
                or prep[:6] != (384, first_h, 64, 288, 0, base)
                or (initial, prep[31], last, s[31]) != (first_h, first_h, last_h, last_h)
                or s[24:27] != (base + 16, base + 128, base + (128 if body else 0))
                or not ri_before & 0x20000 or (ri_before ^ ri_after) & ~0x10000 or any(w[116:])):
            raise ValueError(f"Unexpected VGC1 guard at {i}")
        t = row["witness"]
        row["opening"] = relative([t["start"]] * 2, row["next_field"]["count"])
        row["write_phase"] = relative(row["write_issue"], row["launch"]["count"])
        row["first_count"] = delta(t["first"], t["start"])
        row["end_count"] = delta(t["end"], t["start"])
        if body == 2:
            row["issue_phases"] = [
                relative([lo] * 2, row["next_field"]["count"]) for lo, _ in row["cuts"]
            ]
            row["load_counts"] = [delta(hi, lo) for lo, hi in row["cuts"]]
            row["slip"] = [delta(lo, row["next_field"]["count"][1]) - 1632 - 48 * j
                           for j, (lo, _) in enumerate(row["cuts"])]
            if (row["cuts"][0] != [t["start"], t["first"]] or row["cuts"][-1][1] != t["end"]
                    or any(not 0 < count <= 128 for count in row["load_counts"])
                    or any(not 0 <= slip <= 64 for slip in row["slip"])):
                raise ValueError(f"Unexpected VGC1 paced cuts at {i}")
        elif body > 2:
            row["prefix_count"] = delta(row["landmark"], t["start"])
            if not row["first_count"] < row["prefix_count"] < row["end_count"]:
                raise ValueError(f"Unexpected VGC1 landmark at {i}")
    return dict(sha256=sha256(raw).hexdigest(), total=total, complete=complete, failed=failed, rows=rows,
                video=vi, write_pc=write_pc, long_pc=long_pc, dependent_pc=dependent_pc, paced_pc=paced_pc)


def compare(report):
    rows = {(r["visit"], r["body"], r["mode"]): r for r in report["rows"] if not r["flags"]}
    contrasts = []
    for visit in range(2):
        for body in BODIES:
            for trial, control in (("hold_open", "hold_closed"), ("close", "hold_closed"), ("close", "hold_open")):
                a, b = (rows.get((visit, body, mode)) for mode in (trial, control))
                if a is None or b is None:
                    continue
                write = intersection(a["write_phase"], b["write_phase"])
                opening = intersection(a["opening"], b["opening"])
                r = dict(visit=visit, body=body, trial=trial, control=control, write=write, opening=opening)
                if write is not None and opening is not None:
                    r["first_count"] = a["first_count"] - b["first_count"]
                    if "prefix_count" in a:
                        r["prefix_count"] = a["prefix_count"] - b["prefix_count"]
                    elif body != "paced48":
                        r["end_count"] = a["end_count"] - b["end_count"]
                    if "issue_phases" in a:
                        r["slots"] = []
                        for ap, bp, ac, bc in zip(a["issue_phases"], b["issue_phases"],
                                                   a["load_counts"], b["load_counts"], strict=True):
                            phase = intersection(ap, bp)
                            r["slots"].append(dict(phase=phase, signed_count=ac - bc if phase is not None else None))
                contrasts.append(r)
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["contrasts"] = compare(report)
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"VGC1 {report['complete']}/{report['total']} visits, flags 0x{report['failed']:02x}")
        for row in report["rows"]:
            if row["flags"]:
                print(f"visit {row['visit']} {row['mode']} {row['body']} flags 0x{row['flags']:02x}")
        for row in report["contrasts"]:
            if row["opening"] is None or row["write"] is None:
                continue
            summary = {key: row[key] for key in ("first_count", "prefix_count", "end_count", "slots") if key in row}
            print(f"visit {row['visit']} {row['body']} {row['trial']} − {row['control']} {summary}")
    return int(args.check and (bool(report["failed"]) or report["complete"] != report["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
