#!/usr/bin/env python3
"""Decode the CPU and graphics sweep across a one-slot VI deadline."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">20I")
TRIAL = struct.Struct(">79I")
VISITS, SLOTS = 3, 3
SIZE = HEADER.size + VISITS * SLOTS * SLOTS * TRIAL.size
MI_SP, MI_VI, MI_DP = 1, 8, 0x20
CHECKSUM = 4 * sum((i ^ 0x5a3) * 17 + 3 for i in range(2048))
COLOR, GUARD = 0x6be16be1, 0xa75819de
TIMING_TOLERANCE = {"cpu": 4096, "graphics": 2048, "deadline": 4096}


def difference(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def irq(w):
    return dict(raw=list(w[:2]), mi=w[2], after_ack=w[3], status=w[4],
                cursor=w[5], end=w[6], handler=list(w[7:9]))


def field(w):
    return dict(raw=list(w[:2]), handler=list(w[2:4]), **dict(zip(
        ("mi", "after_ack", "beam", "before", "after", "posted", "dropped"), w[4:], strict=True)))


def row(w):
    r = dict(zip(("failed", "cpu_slot", "gfx_slot", "beam", "anchor", "active_work",
                  "steps", "checksum", "index", "graphics_ready"), w[:10], strict=True))
    for i, name in enumerate(("work", "release", "graphics_entry", "graphics_receive", "first", "second"), 5):
        r[name] = list(w[2*i:2*i+2])
    r.update(taken=list(w[22:24]), pixels=list(w[24:27]), guards=w[27],
             sp=irq(w[28:37]), dp=irq(w[37:46]),
             fields=[field(w[i:i+11]) for i in range(46, TRIAL.size // 4, 11)])
    deadline = r["fields"][1]["handler"]
    done = [r["work"][1]] * 2
    r["timing"] = dict(
        cpu_active=[r["active_work"]] * 2,
        cpu_wall=difference(done, [r["work"][0]] * 2),
        graphics_wait=difference(r["graphics_receive"], r["graphics_entry"]),
        release_to_sp=difference(r["sp"]["raw"], r["release"]),
        sp_to_dp=difference(r["dp"]["raw"], r["sp"]["raw"]),
        release_to_dp=difference(r["dp"]["raw"], r["release"]),
        cpu_minus_second_post=difference(done, deadline),
        dp_minus_second_post=difference(r["dp"]["raw"], deadline),
        graphics_post_minus_second_post=difference(r["dp"]["handler"], deadline),
        receive_minus_second_post=difference(r["first"], deadline),
    )
    return r


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x564d4431, 1, 1):
        raise ValueError("Missing completed VI mailbox deadline report")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], complete=h[5],
                walk=h[6], start=h[7], end=h[8], checksum=h[9], steps=h[10], visit_count=h[11],
                width=h[12], rows=h[13], work_offsets=list(h[14:17]), gfx_offsets=list(h[17:20]),
                visits=[[[row(next(rows)) for _ in range(SLOTS)] for _ in range(SLOTS)]
                        for _ in range(VISITS)])


def each(report):
    for visit, arms in enumerate(report["visits"]):
        for cpu, timings in enumerate(arms):
            for gfx, r in enumerate(timings):
                yield visit, cpu, gfx, r


def ordered(a, b):
    return 0 < a[0] <= a[1] <= b[0] <= b[1]


def functional(report):
    issues = []
    if (report["failed"], report["tv"], report["complete"], report["checksum"], report["steps"],
            report["visit_count"], report["width"], report["rows"]) != (0, 1, 27, CHECKSUM, 8192, VISITS, 320, 64):
        issues.append(f"Setup {report['failed']:#x}, {report['complete']}/27 completed")
    if report["end"] - report["start"] != 56 or report["walk"] & 8191 or report["start"] & 15:
        issues.append("Command range or walker alignment")
    for visit, cpu, gfx, r in each(report):
        issues.extend(trial_issues(r, visit, cpu, gfx, report["work_offsets"][cpu],
                                   report["gfx_offsets"][gfx], report["end"], [COLOR, COLOR, GUARD]))
    return issues


def trial_issues(r, visit, cpu, gfx, work_at, release_at, end, pixels, graphics_post=None):
    issues = []
    label = f"visit {visit} CPU {cpu} graphics {gfx}"
    if (r["failed"] or (r["cpu_slot"], r["gfx_slot"], r["steps"], r["checksum"], r["index"]) !=
            (cpu, gfx, 8192, CHECKSUM, 0) or r["guards"] or r["pixels"] != pixels):
        issues.append(f"{label}: guest flags {r['failed']:#x}, input checksum or render guards")
    if (r["beam"] & 0x3fe != 192 or r["anchor"] != r["fields"][0]["raw"][1]
            or not 0 < r["active_work"] <= r["work"][1] - r["work"][0]):
        issues.append(f"{label}: launch beam, Count anchor or fixed work")
    for stamp, target in ((r["work"], work_at), (r["release"], release_at)):
        if not target <= stamp[0] - r["anchor"] <= target + 4096 or stamp[0] > stamp[1]:
            issues.append(f"{label}: planned deadline and actual issue")
    for key, bit in (("sp", MI_SP), ("dp", MI_DP)):
        e = r[key]
        if not e["mi"] & bit or e["after_ack"] & bit or not ordered(e["raw"], e["handler"]):
            issues.append(f"{label}: raw {key.upper()} and ACK")
    dp, sp = r["dp"], r["sp"]
    if graphics_post is None:
        graphics_post = dp["handler"]
    if (sp["cursor"] != 28 or sp["status"] & 0x24f != 0x243 or sp["end"] != end or dp["status"] & 0x742
            or dp["cursor"] != dp["end"] or dp["end"] != end or
            r["graphics_ready"] != (graphics_post[1] <= r["graphics_entry"][0])):
        issues.append(f"{label}: RSP completion, terminal DPC range or software completion readiness")
    if not (ordered(r["work"], r["graphics_entry"]) and ordered(r["graphics_entry"], r["graphics_receive"])
            and ordered(graphics_post, r["graphics_receive"]) and ordered(r["graphics_receive"], r["first"])
            and ordered(r["first"], r["second"])):
        issues.append(f"{label}: work, graphics receive and VI consume order")
    fields = r["fields"]
    if any(not ordered(e["raw"], e["handler"]) or not e["mi"] & MI_VI or e["after_ack"] & MI_VI
           for e in fields if e["raw"][1]):
        issues.append(f"{label}: raw VI and ACK")
    first, deadline, third = fields
    late = deadline["handler"][1] <= r["first"][0]
    expected = [(0, 1, 1, 0), (1, 1, 0, 2), (0, 3, 3, 0)] if late else [
        (0, 1, 1, 0), (0, 2, 2, 0), (0, 0, 0, 0)]
    actual = [tuple(e[key] for key in ("before", "after", "posted", "dropped")) for e in fields]
    selected = third if late else deadline
    if (not ordered(first["handler"], r["first"]) or not ordered(selected["handler"], r["second"])
            or not late and not ordered(r["first"], deadline["handler"])
            or r["taken"] != [1, 3 if late else 2] or actual != expected
            or not late and third["raw"][1]):
        issues.append(f"{label}: mailbox post results and consumed fields")
    for older, newer in zip(fields, fields[1:]):
        if newer["raw"][1]:
            lo, hi = difference(newer["raw"], older["raw"])
            if not 777000 <= lo <= hi <= 790000:
                issues.append(f"{label}: VI period {lo}..{hi}")
    return issues


def ranges(reports):
    result = {}
    for cpu in range(SLOTS):
        for gfx in range(SLOTS):
            rows = [visit[cpu][gfx] for report in reports for visit in report["visits"]]
            timings = {key: [min(r["timing"][key][0] for r in rows), max(r["timing"][key][1] for r in rows)]
                       for key in rows[0]["timing"]}
            result[f"{cpu}/{gfx}"] = dict(timing=timings, second_fields=sorted({r["taken"][1] for r in rows}))
    return result


def timing_issues(report, reference):
    scores = {"cpu": [], "graphics": [], "deadline": []}
    graded = {"cpu": ("cpu_active", "cpu_wall"), "graphics": ("release_to_sp", "sp_to_dp", "release_to_dp"),
              "deadline": ("graphics_wait", "cpu_minus_second_post", "dp_minus_second_post",
                           "receive_minus_second_post")}
    for visit, cpu, gfx, row in each(report):
        want = reference[f"{cpu}/{gfx}"]
        label = f"visit {visit} CPU {cpu} graphics {gfx}"
        if row["taken"][1] not in want["second_fields"]:
            scores["deadline"].append(f"{label}: consumed field {row['taken'][1]}, expected {want['second_fields']}")
        for category, keys in graded.items():
            for key in keys:
                lo, hi = row["timing"][key]
                lower, upper = want["timing"][key]
                margin = TIMING_TOLERANCE[category]
                if not lower - margin <= lo <= hi <= upper + margin:
                    scores[category].append(f"{label}: {key} {lo:+d}..{hi:+d} outside "
                                            f"{lower-margin:+d}..{upper+margin:+d} Count")
    return scores


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and not args.reference:
        parser.error("--check-timing needs measured --reference console packets")
    try:
        report = decode(args.packet.read_bytes())
        refs = [decode(p.read_bytes()) for p in args.reference]
        if any(functional(ref) or any(ref[k] != report[k] for k in (
                "work_offsets", "gfx_offsets", "walk", "start", "end")) for ref in refs):
            raise ValueError("References must pass functional checks and match layout and schedule")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["functional_issues"] = functional(report)
    report["ranges"] = ranges([report])
    if refs:
        reference = ranges(refs)
        report["reference"] = reference
        report["signed_deviations"] = {arm: {key: difference(interval, reference[arm]["timing"][key])
                                             for key, interval in r["timing"].items()}
                                       for arm, r in report["ranges"].items()}
        report["timing_issues"] = timing_issues(report, reference) if not report["functional_issues"] else None
    print(json.dumps({k: v for k, v in report.items() if not args.summary or k != "visits"}, indent=2))
    if (args.check or args.check_timing) and report["functional_issues"]:
        parser.exit(1)
    if args.check_timing and any(report["timing_issues"].values()):
        parser.exit(1)


if __name__ == "__main__":
    main()
