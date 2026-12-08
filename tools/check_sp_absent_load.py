#!/usr/bin/env python3
"""Compare the dependent absent-RDRAM LW against a fixed-PC SP DMEM sham."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">12I")
ROW = struct.Struct(">29I")
STRUCT_SPACING = struct.Struct(">31I")
ARMS = ("sham", "absent_lw")
SPACING_ARMS = ("immediate_sham", "immediate_lw", "spaced_sham", "spaced_lw")
VISITS = 4
STATE = ("sp", "pc", "full", "busy", "mi", "dpc", "ri_mode", "ri_select", "ri_refresh")
CANARY = [0x35cb821e, 0xac721b3d, 0xf5836107]
LOADS = 120


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Short absent-load packet of {len(raw)} bytes")
    magic, version, ready, failed, tv, ram, complete, mi, installed, absent, words, slot = HEADER.unpack_from(raw)
    spacing = magic == 0x53414c32
    if magic not in (0x53414c31, 0x53414c32) or (version, ready) != (1, 1):
        raise ValueError("Missing complete absent-load packet")
    layout = STRUCT_SPACING if spacing else ROW
    arms = SPACING_ARMS if spacing else ARMS
    state = (*STATE, "mi_init") if spacing else STATE
    if len(raw) != HEADER.size + VISITS * len(arms) * layout.size:
        raise ValueError(f"Unexpected absent-load packet length {len(raw)}")
    rows = []
    before, after = 4, 4 + len(state)
    canaries = after + len(state)
    for (visit, arm), w in zip(product(range(VISITS), arms), layout.iter_unpack(raw[HEADER.size:]), strict=True):
        rows.append(dict(visit=visit, arm=arm, count=list(w[:3]), elapsed=(w[1] - w[0]) & MASK,
                         sync_tail=(w[2] - w[1]) & MASK, value=w[3],
                         before=dict(zip(state, w[before:after], strict=True)),
                         after=dict(zip(state, w[after:canaries], strict=True)),
                         canary_before=list(w[canaries:canaries + 3]),
                         canary_after=list(w[canaries + 3:-1]), code_errors=w[-1]))
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, ram=ram, complete=complete, mi_version=mi,
                installed=installed, absent=absent, code_words=words, slot=slot, rows=rows)


def expected():
    value = 0x749
    for _ in range(LOADS):
        value = (value + 23) ^ 0x31a2
    return value ^ 0x842e


def idle(s):
    return (s["sp"] & 0xd == 1 and not (s["full"] or s["busy"] or s["mi"] & 0x21 or s["dpc"] & 0x742)
            and s["ri_refresh"] & (1 << 17))


def functional(report):
    arms = len(report["rows"])
    if (report["failed"], report["tv"], report["ram"], report["complete"]) != (0, 1, 0x800000, arms):
        return [f"Setup or guest failure {report['failed']:#x}, {report['complete']}/{arms} arms"]
    errors = []
    installed = report["installed"]
    if (installed not in (0x3b0804, 0x3e0804) or report["absent"] != installed + 0x800000 or
            (report["mi_version"], report["code_words"], report["slot"])
            != (0x02020102, 13 if arms == 16 else 12, 1)):
        errors.append("Checked topology and fixed opcode layout")
    for row in report["rows"]:
        name = f"{row['visit']}/{row['arm']}"
        a, b = row["before"], row["after"]
        if not idle(a) or not idle(b) or any(a.get(k) != b.get(k) for k in ("pc", "ri_mode", "ri_select", "mi_init")):
            errors.append(f"{name}: halted SP, idle DPC and RI context")
        if row["code_errors"] or row["canary_before"] != CANARY or row["canary_after"] != CANARY:
            errors.append(f"{name}: code and installed canaries")
        if row["value"] != expected() or not 0 < row["elapsed"] < 100000 or not 0 < row["sync_tail"] < 100000:
            errors.append(f"{name}: zero-load branch witness and Count")
    return errors


def contrasts(report):
    if len(report["rows"]) == VISITS * len(SPACING_ARMS):
        results = []
        for visit in range(VISITS):
            immediate_sham, immediate, spaced_sham, spaced = report["rows"][4 * visit:4 * visit + 4]
            immediate_delta = immediate["elapsed"] - immediate_sham["elapsed"]
            spaced_delta = spaced["elapsed"] - spaced_sham["elapsed"]
            results.append(dict(visit=visit, order=[SPACING_ARMS[i ^ visit] for i in range(4)],
                                immediate=immediate_delta, spaced=spaced_delta,
                                spaced_minus_immediate=spaced_delta - immediate_delta))
        return results
    return [dict(visit=visit, first=ARMS[visit & 1], count=load["elapsed"] - sham["elapsed"],
                 sync_tail=load["sync_tail"] - sham["sync_tail"])
            for visit, (sham, load) in enumerate(zip(report["rows"][::2], report["rows"][1::2], strict=True))]


def windows(reports):
    out = {}
    for report in reports:
        for pair in contrasts(report):
            if "order" in pair:
                for key in ("immediate", "spaced", "spaced_minus_immediate"):
                    out.setdefault(key, []).append(pair[key])
            else:
                for key in ("all", pair["first"] + "_first"):
                    out.setdefault(key, []).append(pair["count"])
    return {key: [min(v), max(v)] for key, v in sorted(out.items())}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    p.add_argument("--check-timing", action="store_true")
    args = p.parse_args()
    if args.check_timing and len(args.reference) < 2:
        p.error("--check-timing requires two independent cold console packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        report.update(functional_issues=errors)
        if not errors:
            report.update(contrasts=contrasts(report), windows=windows([report]))
        if args.reference and not errors:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if any(functional(x) for x in refs) or len({x["sha256"] for x in refs}) != len(refs):
                raise ValueError("References must be distinct and functionally complete")
            if any(len(x["rows"]) != len(report["rows"]) for x in refs):
                raise ValueError("References must use the same dependency matrix")
            misses = []
            report["comparison"] = {}
            for key, (lo, hi) in windows(refs).items():
                a, b = report["windows"][key]
                overlaps = a <= hi and b >= lo
                report["comparison"][key] = dict(physical=[lo, hi], observed=[a, b], signed=[a - hi, b - lo],
                                                 overlaps=overlaps)
                if not overlaps:
                    misses.append(key)
            report["timing_issues"] = misses
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(errors or args.check_timing and report["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
