#!/usr/bin/env python3
"""Compare CPU opcode and dependent-load costs in idle SP memory and RDRAM."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">30I")
TRIAL = struct.Struct(">13I")
PHASE_HEADER = struct.Struct(">41I")
PHASE_TRIAL = struct.Struct(">19I")
VISITS = 8
KINDS = ("fetch", "load", "alu")
SIZES = (32, 96)
LOCATIONS = ("cached_rdram", "uncached_rdram", "dmem", "imem")
MIXED_LOCATIONS = ("dmem_same", "dmem_opposite", "imem_same", "imem_opposite")
SIZE = HEADER.size + VISITS * len(KINDS) * len(SIZES) * len(LOCATIONS) * TRIAL.size
MASK = 0xffffffff
DEVICES = ("vi_control", "beam", "ai_control", "ai_len", "ai_status", "dpc", "pi", "si")
SP = ("status", "pc", "full", "busy", "mi")


def decode(raw):
    if raw[:8] == b"SCT1\0\0\0\2":
        return decode_phased(raw)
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

    return dict(sha256=sha256(raw).hexdigest(), version=version, profile=0, failed=failed, tv=tv, rdram=ram, visits=visits,
                complete=complete, startup=dict(zip(DEVICES, rest[:8], strict=True)),
                terminal=dict(zip(DEVICES, rest[8:16], strict=True)), prepared=rest[16:19], final=rest[19:],
                trials=[{kind: [{location: row(next(rows)) for location in LOCATIONS} for _ in SIZES]
                         for kind in KINDS} for _ in range(VISITS)])


def exact_cycles(stamps):
    a, b = ((stamps[i + 1] - stamps[i]) & MASK for i in (0, 1))
    c, d = ((stamps[i + 1] - stamps[i]) & MASK for i in (3, 4))
    if a not in (1, 2) or a + b != 4 or c not in (1, 2) or c + d != 3:
        return None
    return 2 * ((stamps[3] - stamps[2]) & MASK) + c - a


def decode_phased(raw):
    if len(raw) != PHASE_HEADER.size + VISITS * 24 * PHASE_TRIAL.size:
        raise ValueError("Invalid phased SCT1 packet length")
    (magic, version, ready, failed, tv, ram, visits, complete, origin,
     runner, ri_before, ri_after, profile, *rest) = PHASE_HEADER.unpack_from(raw)
    if (magic, version, ready, visits) != (0x53435431, 2, 1, VISITS) or profile not in (0, 1, 2):
        raise ValueError("Invalid phased SCT1 header")
    rows = iter(PHASE_TRIAL.iter_unpack(raw[PHASE_HEADER.size:]))

    def row(words):
        stamps, edge, value = words[:6], words[6:8], words[8]
        elapsed = (stamps[3] - stamps[2]) & MASK
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        phase = 2 * (((stamps[2] - origin) & MASK) % 3) + half
        return dict(count=stamps, ri_edge=edge, ri_age=(stamps[2] - edge[1]) & MASK, phase=phase,
                    elapsed=elapsed, clocks=exact_cycles(stamps), value=value,
                    before=dict(zip(SP, words[9:14], strict=True)),
                    after=dict(zip(SP, words[14:], strict=True)))

    locations = MIXED_LOCATIONS if profile else LOCATIONS
    trials = []
    for _ in range(VISITS):
        visit = {kind: [{location: row(next(rows)) for location in locations} for _ in SIZES] for kind in KINDS}
        if profile:
            del visit["fetch"]
        trials.append(visit)
    return dict(sha256=sha256(raw).hexdigest(), version=version, profile=profile, failed=failed,
                tv=tv, rdram=ram, visits=visits, complete=complete, runner=runner,
                origin=origin, ri=[ri_before, ri_after],
                startup=dict(zip(DEVICES, rest[:8], strict=True)), terminal=dict(zip(DEVICES, rest[8:16], strict=True)),
                prepared=[rest[16:19], rest[19:22]], final=[rest[22:25], rest[25:28]], trials=trials)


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
    expected_rows = 128 if report["profile"] else 192
    if (report["failed"] & ~32, report["tv"], report["visits"], report["complete"]) != (0, 1, VISITS, expected_rows):
        errors.append(f"Setup {report['failed']:#x}, {report['complete']}/{expected_rows} arms")
    if report["rdram"] & 4095 or not 0 < report["rdram"] < 0x800000:
        errors.append("RDRAM replica alignment")
    expected = [expected_image()] * 3
    if report["version"] == 2:
        expected = ([[row[0]] * 3 for row in report["prepared"]] if report["profile"]
                    else [expected, [0] * 3])
    if report["prepared"] != expected or report["final"] != expected:
        errors.append("Authored opcode, data or guard hashes")
    if not all(quiet(report[key]) for key in ("startup", "terminal")):
        errors.append("Idle CPU timing device state")
    for visit, trials in enumerate(report["trials"]):
        for kind, samples in trials.items():
            for steps, row in zip(SIZES, samples, strict=True):
                for loc, trial in row.items():
                    name = f"visit {visit} {kind}/{steps}/{loc}"
                    if trial["value"] != witness(kind, steps):
                        errors.append(f"{name}: execution witness")
                    a, b = trial["before"], trial["after"]
                    if not halted(a) or not halted(b) or a["pc"] != b["pc"]:
                        errors.append(f"{name}: halted SP with idle DMA")
                    if not 0 < trial["elapsed"] < 100000:
                        errors.append(f"{name}: Count bracket")
                    if report["version"] == 2:
                        phase = visit if visit < 6 else (7 - visit) * 3
                        if (trial["phase"] != phase or trial["clocks"] is None or
                                not 64 <= trial["ri_age"] <= 128 or
                                ((trial["ri_edge"][1] - trial["ri_edge"][0]) & MASK) > 128):
                            errors.append(f"{name}: BANK or opening phase")
    return errors


def range_of(values):
    values = list(values)

    return [min(values), max(values)]


def visits(report):
    locations = MIXED_LOCATIONS if report["profile"] else LOCATIONS
    for t in report["trials"]:
        out = {}
        for kind, samples in t.items():
            for size, row in zip(SIZES, samples, strict=True):
                for loc, v in row.items():
                    out[f"{kind}/{size}/{loc}"] = v["elapsed"]
                    if "cached_rdram" in row:
                        out[f"{kind}/{size}/{loc}/minus_cached"] = v["elapsed"] - row["cached_rdram"]["elapsed"]
                    if loc in ("dmem", "imem"):
                        out[f"{kind}/{size}/{loc}/minus_uncached"] = v["elapsed"] - row["uncached_rdram"]["elapsed"]
            for loc in locations:
                short, long = [row[loc]["elapsed"] for row in samples]
                out[f"{kind}/{loc}/long_minus_short"] = long - short
        for loc in locations:
            for size in SIZES:
                out[f"load_minus_alu/{size}/{loc}"] = out[f"load/{size}/{loc}"] - out[f"alu/{size}/{loc}"]
            out[f"load_minus_alu/{loc}/long_minus_short"] = (
                out[f"load_minus_alu/96/{loc}"] - out[f"load_minus_alu/32/{loc}"])
            if report["version"] == 2:
                load_short, load_long = (row[loc]["clocks"] for row in t["load"])
                alu_short, alu_long = (row[loc]["clocks"] for row in t["alu"])
                if None not in (load_short, load_long, alu_short, alu_long):
                    out[f"load_minus_alu/{loc}/long_minus_short_cpu_clocks"] = (
                        (load_long - load_short) - (alu_long - alu_short))
        if report["profile"]:
            for bank in ("dmem", "imem"):
                same = out.get(f"load_minus_alu/{bank}_same/long_minus_short_cpu_clocks")
                opposite = out.get(f"load_minus_alu/{bank}_opposite/long_minus_short_cpu_clocks")
                if same is not None and opposite is not None:
                    out[f"{bank}/opposite_minus_same_cpu_clocks"] = opposite - same
        yield out


def ranges(reports):
    visits_flat = [v for report in reports for v in visits(report)]
    common = set.intersection(*(set(row) for row in visits_flat))
    return {k: range_of(row[k] for row in visits_flat) for k in sorted(common)}


def compare(report, references):
    physical = ranges(references)
    return {k: dict(physical=physical[k], signed=[a - physical[k][1], b - physical[k][0]],
                    overlaps=physical[k][0] <= b and a <= physical[k][1])
            for k, (a, b) in ranges([report]).items()}


def reference_misses(report, references):
    def phase(index):
        return index if index < 6 else (7 - index) * 3

    admitted = {}
    for ref in references:
        for index, values in enumerate(visits(ref)):
            key = phase(index) if report["version"] == 2 else None
            admitted.setdefault(key, []).append(values)
    misses = []
    for index, values in enumerate(visits(report)):
        key = phase(index) if report["version"] == 2 else None
        rows = admitted.get(key, [])
        for name, value in values.items():
            observed = [row[name] for row in rows if name in row]
            if not observed or not min(observed) <= value <= max(observed):
                misses.append(dict(visit=index, phase=key, metric=name, observed=value,
                                   reference=range_of(observed) if observed else None))
    return misses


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
            if any(ref["profile"] != report["profile"] and not (ref["profile"] and report["profile"]) for ref in refs):
                raise ValueError("References must use the same legacy or mixed aperture")
            result["comparison"] = compare(report, refs)
            if args.check_timing:
                if any(ref["version"] != report["version"] for ref in refs):
                    raise ValueError("Timed references must share the sampler version")
                result["timing_reference_misses"] = reference_misses(report, refs)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(errors or report["failed"] or result.get("timing_reference_misses"))


if __name__ == "__main__":
    raise SystemExit(main())
