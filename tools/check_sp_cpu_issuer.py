#!/usr/bin/env python3
"""Check dependent SP-local CPU loads and stores by instruction issuer."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_sp_cpu_timing import MASK, range_of

HEADER = struct.Struct(">40I")
TRIAL = struct.Struct(">26I")
OPERATIONS = ("sham", "lw", "sw")
LENGTHS = (32, 96)
ISSUERS = ("cached_rdram", "dmem", "imem")
BANKS = ("dmem", "imem")
VISITS = 4
ARMS = tuple(product(OPERATIONS, LENGTHS, ISSUERS, BANKS))
SIZE = HEADER.size + VISITS * len(ARMS) * TRIAL.size
QUIET = ("vi_control", "vi_current", "ai_control", "ai_len", "ai_status", "pi_status", "si_status")
BUS = ("sp_status", "sp_pc", "sp_full", "sp_busy", "mi", "dpc_start", "dpc_end", "dpc_current", "dpc_status")
DATA_TAG = 0x9d0130a7


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} SP issuer bytes, got {len(raw)}")
    magic, version, ready, failed, tv, code_phys, visits, complete, *tail = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x53434931, 1, 1):
        raise ValueError("Missing completed SP issuer report")
    rows = []
    axes = ((visit, *arm) for visit in range(VISITS) for arm in ARMS)
    for (visit, operation, steps, issuer, bank), w in zip(axes, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        rows.append(dict(visit=visit, operation=operation, steps=steps, issuer=issuer, bank=bank,
                         count=list(w[:3]), elapsed=(w[1] - w[0]) & MASK,
                         sync_tail=(w[2] - w[1]) & MASK, value=w[3],
                         before=dict(zip(BUS, w[4:13], strict=True)),
                         after=dict(zip(BUS, w[13:22], strict=True)),
                         data_before=w[22], data_after=w[23], code_errors=w[24], data_guards=w[25]))
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, code_phys=code_phys,
                visits=visits, complete=complete, startup=dict(zip(QUIET, tail[:7], strict=True)),
                terminal=dict(zip(QUIET, tail[7:14], strict=True)),
                startup_bus=dict(zip(BUS, tail[14:23], strict=True)),
                terminal_bus=dict(zip(BUS, tail[23:], strict=True)), rows=rows)


def data_hash(operation, written=0):
    words = ((DATA_TAG ^ i) if operation == "sw" and i >= written else (i + 1) * 4
             for i in range(LENGTHS[-1]))
    checksum = 2166136261
    for word in words:
        checksum = ((checksum ^ word) * 16777619) & MASK
    return checksum


def quiet(d):
    return (not d["vi_control"] & 3 and not d["ai_control"] & 1 and not d["ai_len"]
            and not d["ai_status"] & 0x80000000 and not (d["pi_status"] | d["si_status"]) & 3)


def bus_idle(s):
    return (s["sp_status"] & 0xd == 1 and not (s["sp_full"] or s["sp_busy"] or s["mi"] & 0x21)
            and not s["dpc_status"] & 0x742)


def functional(report):
    if (report["failed"], report["tv"], report["visits"], report["complete"]) != (0, 1, VISITS, VISITS * len(ARMS)):
        return [f"Setup {report['failed']:#x}, {report['complete']}/{VISITS * len(ARMS)} arms"]
    errors = []
    if report["code_phys"] & 4095 != 0x200 or not 0 < report["code_phys"] < 0x400000:
        errors.append("Cached RDRAM instruction placement")
    if not all(quiet(report[k]) for k in ("startup", "terminal")):
        errors.append("Quiet VI/AI/PI/SI")
    if not all(bus_idle(report[k]) for k in ("startup_bus", "terminal_bus")):
        errors.append("Halted SP and quiet DPC at fixture endpoints")
    for row in report["rows"]:
        op, steps, issuer, bank = (row[k] for k in ("operation", "steps", "issuer", "bank"))
        name = f"visit {row['visit']} {op}/{steps}/{issuer}/{bank}"
        if row["value"] != ((steps * 4) ^ 0x3c59):
            errors.append(f"{name}: dependent return value")
        if (row["data_before"], row["data_after"]) != (data_hash(op), data_hash(op, steps)):
            errors.append(f"{name}: target data and untouched tail")
        if row["code_errors"] or row["data_guards"]:
            errors.append(f"{name}: code replicas and data guards")
        a, b = row["before"], row["after"]
        stable = ("sp_pc", "dpc_start", "dpc_end", "dpc_current")
        if not (bus_idle(a) and bus_idle(b)) or any(a[k] != b[k] for k in stable):
            errors.append(f"{name}: halted SP, idle DPC and raw MI")
        if not (0 < row["elapsed"] < 100000 and 0 < row["sync_tail"] < 100000):
            errors.append(f"{name}: Count order")
    return errors


def visits(report):
    rows = {(r["visit"], r["operation"], r["steps"], r["issuer"], r["bank"]): r for r in report["rows"]}
    for visit in range(VISITS):
        values = {}
        for op, steps, issuer, bank in ARMS:
            row = rows[visit, op, steps, issuer, bank]
            key = f"{op}/{steps}/{issuer}/{bank}"
            values[key] = row["elapsed"]
            values[f"{key}/through_sync"] = row["elapsed"] + row["sync_tail"]
            values[f"{key}/sync_tail"] = row["sync_tail"]
        for steps, issuer, bank in product(LENGTHS, ISSUERS, BANKS):
            suffix = f"{steps}/{issuer}/{bank}"
            for op in ("lw", "sw"):
                contrast = f"{op}_minus_sham/{suffix}"
                values[contrast] = values[f"{op}/{suffix}"] - values[f"sham/{suffix}"]
                if issuer != "cached_rdram":
                    cached = f"{op}_minus_sham/{steps}/cached_rdram/{bank}"
                    values[f"{contrast}/minus_cached"] = values[contrast] - values[cached]
        for op, issuer, bank in product(OPERATIONS, ISSUERS, BANKS):
            for measure in (op,) if op == "sham" else (op, f"{op}_minus_sham"):
                values[f"{measure}/{issuer}/{bank}/long_minus_short"] = (
                    values[f"{measure}/96/{issuer}/{bank}"] - values[f"{measure}/32/{issuer}/{bank}"])
        yield values


def ranges(reports):
    samples = [visit for report in reports for visit in visits(report)]
    return {k: range_of(v[k] for v in samples) for k in samples[0]}


def compare(observed, physical):
    return {key: dict(observed=[lo, hi], physical=physical[key],
                      signed=[lo - physical[key][1], hi - physical[key][0]],
                      overlaps=lo <= physical[key][1] and physical[key][0] <= hi)
            for key, (lo, hi) in observed.items()}


def timing_issues(comparison):
    # Score the dependent access and the difference between issuers.
    # Absolute opcode and SYNC-tail timings remain independent observations.
    return [key for key, value in comparison.items()
            if "_minus_sham/" in key and "/long_minus_short" not in key and not value["overlaps"]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true", help="score matched access and issuer contrasts")
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires at least two console --reference packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        result = dict(**report, functional_issues=errors)
        if not errors:
            result.update(contrasts=list(visits(report)), ranges=ranges([report]))
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if any(functional(ref) or ref["code_phys"] != report["code_phys"] for ref in refs):
                raise ValueError("References must pass functional checks at the same cached address")
            if len({ref["sha256"] for ref in refs}) != len(refs):
                raise ValueError("Reference packets must be distinct")
            if not errors:
                result["comparison"] = compare(result["ranges"], ranges(refs))
                result["timing_issues"] = timing_issues(result["comparison"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))
    return bool(errors or args.check_timing and result["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
