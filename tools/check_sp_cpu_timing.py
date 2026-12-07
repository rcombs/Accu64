#!/usr/bin/env python3
"""Compare CPU opcode and dependent-load costs in idle SP memory and RDRAM."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">30I")
TRIAL = struct.Struct(">13I")
VISITS = 8
KINDS = ("fetch", "load", "alu")
SIZES = (32, 96)
LOCATIONS = ("cached_rdram", "uncached_rdram", "dmem", "imem")
SIZE = HEADER.size + VISITS * len(KINDS) * len(SIZES) * len(LOCATIONS) * TRIAL.size
MASK = 0xffffffff
DEVICES = ("vi_control", "beam", "ai_control", "ai_len", "ai_status", "dpc", "pi", "si")
SP = ("status", "pc", "full", "busy", "mi")


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} SP CPU timing bytes, got {len(raw)}")
    magic, version, ready, failed, tv, ram, visits, complete, *rest = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x53435431, 1, 1):
        raise ValueError("Missing completed SP CPU timing report")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))

    def row(words):
        return dict(count=list(words[:2]), elapsed=(words[1] - words[0]) & MASK, value=words[2],
                    before=dict(zip(SP, words[3:8], strict=True)),
                    after=dict(zip(SP, words[8:], strict=True)))

    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, rdram=ram, visits=visits,
                complete=complete, startup=dict(zip(DEVICES, rest[:8], strict=True)),
                terminal=dict(zip(DEVICES, rest[8:16], strict=True)), prepared=rest[16:19], final=rest[19:],
                trials=[{kind: [{location: row(next(rows)) for location in LOCATIONS} for _ in SIZES]
                         for kind in KINDS} for _ in range(VISITS)])


def expected_image():
    first, last = 0x1f0, 0xb90
    region = [0x719dbba8] * ((last - first) // 4)
    for at, pairs in ((0x200, 96), (0x600, 32)):
        words = [0x00801025, *([0x24420049, 0x384216ef] * pairs), 0x03e00008, 0x3842b985]
        i = (at - first) // 4
        region[i:i + len(words)] = words
    i = (0xa00 - first) // 4
    region[i:i + 96] = range(4, 385, 4)
    h = 2166136261
    for word in region:
        h = ((h ^ word) * 16777619) & MASK
    return h


def witness(kind, steps):
    if kind != "fetch":
        return (steps * 4) ^ 0xd25c
    value = 0x5972
    for _ in range(steps):
        value = ((value + 73) & MASK) ^ 0x16ef
    return value ^ 0xb985


def quiet(d):
    return (not d["vi_control"] & 3 and not d["ai_control"] & 1 and not d["ai_len"]
            and not d["ai_status"] & 0x80000000 and not d["dpc"] & 0x742 and not (d["pi"] | d["si"]) & 3)


def halted(s):
    return s["status"] & 0xd == 1 and not (s["full"] or s["busy"] or s["mi"] & 1)


def functional(report):
    errors = []
    if (report["failed"], report["tv"], report["visits"], report["complete"]) != (0, 1, VISITS, 192):
        errors.append(f"Setup {report['failed']:#x}, {report['complete']}/192 arms")
    if report["rdram"] & 4095 or not 0 < report["rdram"] < 0x800000:
        errors.append("RDRAM replica alignment")
    expected = [expected_image()] * 3
    if report["prepared"] != expected or report["final"] != expected:
        errors.append("Authored opcode, data or guard hashes")
    if not all(quiet(report[key]) for key in ("startup", "terminal")):
        errors.append("Idle CPU timing device state")
    for visit, trials in enumerate(report["trials"], 1):
        for kind in KINDS:
            for steps, row in zip(SIZES, trials[kind], strict=True):
                for loc, trial in row.items():
                    name = f"visit {visit} {kind}/{steps}/{loc}"
                    if trial["value"] != witness(kind, steps):
                        errors.append(f"{name}: execution witness")
                    a, b = trial["before"], trial["after"]
                    if not halted(a) or not halted(b) or a["pc"] != b["pc"]:
                        errors.append(f"{name}: halted SP with idle DMA")
                    if not 0 < trial["elapsed"] < 100000:
                        errors.append(f"{name}: Count bracket")
    return errors


def range_of(values):
    values = list(values)

    return [min(values), max(values)]


def visits(report):
    for t in report["trials"]:
        out = {}
        for kind in KINDS:
            for size, row in zip(SIZES, t[kind], strict=True):
                for loc, v in row.items():
                    out[f"{kind}/{size}/{loc}"] = v["elapsed"]
                    out[f"{kind}/{size}/{loc}/minus_cached"] = v["elapsed"] - row["cached_rdram"]["elapsed"]
                    if loc in ("dmem", "imem"):
                        out[f"{kind}/{size}/{loc}/minus_uncached"] = v["elapsed"] - row["uncached_rdram"]["elapsed"]
            for loc in LOCATIONS:
                short, long = [row[loc]["elapsed"] for row in t[kind]]
                out[f"{kind}/{loc}/long_minus_short"] = long - short
        for loc in LOCATIONS:
            for size in SIZES:
                out[f"load_minus_alu/{size}/{loc}"] = out[f"load/{size}/{loc}"] - out[f"alu/{size}/{loc}"]
            out[f"load_minus_alu/{loc}/long_minus_short"] = (
                out[f"load_minus_alu/96/{loc}"] - out[f"load_minus_alu/32/{loc}"])
        yield out


def ranges(reports):
    visits_flat = [v for report in reports for v in visits(report)]
    return {k: range_of(row[k] for row in visits_flat) for k in visits_flat[0]}


def compare(report, references):
    physical = ranges(references)
    return {k: dict(physical=physical[k], signed=[a - physical[k][1], b - physical[k][0]],
                    overlaps=physical[k][0] <= b and a <= physical[k][1])
            for k, (a, b) in ranges([report]).items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and not args.reference:
        parser.error("--check-timing requires console --reference packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        result = dict(**report, functional_issues=errors, ranges=ranges([report]),
                      contrasts=list(visits(report)),
                      units=dict(fetch_long_minus_short_opcodes=128, load_long_minus_short_loads=64))
        if args.reference:
            refs = [decode(p.read_bytes()) for p in args.reference]
            if any(functional(ref) or ref["rdram"] != report["rdram"] for ref in refs):
                raise ValueError("References must pass functional checks and match the RDRAM replica")
            result["comparison"] = compare(report, refs)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(errors or args.check_timing and any(not r["overlaps"] for r in result["comparison"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
