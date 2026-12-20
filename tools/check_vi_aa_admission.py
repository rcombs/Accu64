#!/usr/bin/env python3
"""Decode VAA1 and retain signed, phase-matched VI admission comparisons."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">28I")
ROW = struct.Struct(">58I")
MODES = ("closed", "AA0", "AA1")
WORKLOADS = ("SB", "LW", "four-SB")
PLACES = ("separate", "near")
DEVICE = ("refresh", "sp_status", "dp_status", "dp_current", "dp_end",
          "ai_len", "ai_status", "pi_status", "si_status", "mi")


def delta(after, before):
    return (after - before + 0x80000000) % 0x100000000 - 0x80000000


def decode(raw):
    (magic, version, profile, count, expected, errors, stride, code, demand, live,
     far, near, frame, victim, prime, expected_full, expected_partial, before_full, before_partial,
     after_full, after_partial, full, partial, width, hsync, v_start, x_scale, y_scale) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x56414131, 1, ROW.size) or profile > 2:
        raise ValueError("Unexpected VAA1 packet format")
    if count > expected or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Unexpected VAA1 visit count or truncated packet")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, mode, work, place, age, flags, coverage = words[:7]
        if (visit > 1 or mode >= len(MODES) or work >= len(WORKLOADS) or
                place >= len(PLACES) or coverage > 1):
            raise ValueError(f"Invalid VAA1 visit at row {i}")
        ctrl, h, origin = words[7:10]
        edge = words[18:20]
        active = 4 if work == 2 else 1
        issue, close = words[20:24][:active], words[24:28][:active]
        durations = [delta(end, start) for start, end in zip(issue, close)]
        rows.append(dict(
            visit=visit, mode=MODES[mode], work=WORKLOADS[work], place=PLACES[place],
            age=age, coverage=coverage, flags=flags, vi_control=ctrl, h_start=h,
            vi_origin=origin, prior_tags=words[10:14], final_tags=words[14:18],
            edge=edge, issue=issue, close=close, values=words[28:32][:active],
            opening=[delta(issue[0], edge[1]), delta(issue[0], edge[0])],
            issue_age=[[delta(start, edge[1]), delta(start, edge[0])] for start in issue],
            close_age=[[delta(end, edge[1]), delta(end, edge[0])] for end in close],
            duration=durations, total=delta(close[-1], issue[0]),
            return_cut=dict(zip(("lo", "current", "hi"), words[32:35])),
            prime=dict(zip(("lo", "value", "hi"), words[35:38])),
            before=dict(zip(DEVICE, words[38:48])), after=dict(zip(DEVICE, words[48:58])),
        ))
    return dict(
        sha256=sha256(raw).hexdigest(), profile=profile, count=count, expected=expected, errors=errors,
        code=code, demand=demand, live=live, targets=[far, near], frame=frame, victim_offset=victim,
        prime_offset=prime, frame_expected=[expected_full, expected_partial],
        frame_before=[before_full, before_partial], frame_after=[after_full, after_partial],
        coverage_witness=[full, partial], vi=[width, hsync, v_start, x_scale, y_scale], rows=rows,
    )


def key(r):
    return r["visit"], r["mode"], r["work"], r["place"], r["age"], r["coverage"]


def compare(a, b):
    if a["flags"] or b["flags"] or any(delta(r["edge"][1], r["edge"][0]) <= 0 for r in (a, b)):
        return None
    lo = max(a["opening"][0], b["opening"][0])
    hi = min(a["opening"][1], b["opening"][1])
    if lo > hi:
        return None
    changes = [y - x for x, y in zip(a["duration"], b["duration"])]
    return dict(
        a=key(a), b=key(b), phase=[lo, hi], duration=changes, total=b["total"] - a["total"],
        first_changed=next((i + 1 for i, change in enumerate(changes) if abs(change) > 1), None),
        ri_same_bank=not ((a["before"]["refresh"] ^ b["before"]["refresh"]) & 0x10000),
    )


def pairs(packet):
    rows = {key(r): r for r in packet["rows"]}
    result = []
    for b in rows.values():
        visit, mode, work, place, age, coverage = key(b)
        controls = []
        if mode != "closed":
            controls.append(("minus-closed", (visit, "closed", work, place, age, coverage)))
        if mode == "AA1":
            controls.append(("minus-AA0", (visit, "AA0", work, place, age, coverage)))
        if place == "near":
            controls.append(("near-minus-separate", (visit, mode, work, "separate", age, coverage)))
        if work == "LW":
            controls.append(("LW-minus-SB", (visit, mode, "SB", place, age, coverage)))
        if coverage == 1:
            controls.append(("partial-minus-full", (visit, mode, work, place, age, 0)))
        for name, control in controls:
            if control in rows and (match := compare(rows[control], b)):
                result.append(dict(contrast=name, **match))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    report["paired"] = pairs(report)
    report["references"] = []
    for path in args.reference:
        ref = decode(path.read_bytes())
        if any(report[k] != ref[k] for k in ("profile", "code", "demand", "targets", "frame", "vi")):
            raise ValueError(f"Incompatible VAA1 reference {path}")
        controls = {key(r): r for r in ref["rows"]}
        report["references"].append(dict(sha256=ref["sha256"], differences=[
            match for row in report["rows"] if key(row) in controls and (match := compare(controls[key(row)], row))
        ]))
    print(f"VAA1 profile {report['profile']} {report['count']}/{report['expected']} visits, "
          f"flags 0x{report['errors']:x}, {len(report['paired'])} phase-matched comparisons")
    for item in report["references"]:
        print(f"Matched {len(item['differences'])} visits against {item['sha256']}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return 1 if report["errors"] or report["count"] != report["expected"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
