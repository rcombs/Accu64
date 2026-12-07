#!/usr/bin/env python3
"""Build the private PI source and compare NTSC boot Count qualifications."""

import argparse
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
import struct

BLOCK_BYTES = 16384
BLOCKS = 32
ITERATIONS = 1 << 21
THRESHOLD = 23437500
MASK = (1 << 32) - 1
SIZE = 1704


def payload():
    return struct.pack(">16384I", *((i * 1664525 + 0x91b537cf) & MASK for i in range(16384)))


STAMP = 0x42434e31
PROFILES = ("prod", "reset", "retain")
EARLY = ("count", "compare", "cause", "vi_control", "vi_current", "count_end",
         "reset_before", "reset_after", "stage2_offer", "stage2_enter", "stamp", "ri_select")
SAMPLES = ("elf", "main", "cpu_begin", "cpu_end", "before_guard", "after_guard")


@cache
def expected_cpu():
    v, x, other, step = 0x2468, 0, 0x1357, 0x47
    for _ in range(ITERATIONS):
        v = (v + step) & MASK
        other = (other + 0x25) & MASK
        x ^= v ^ ((other << 3) & MASK)
        step = (step + 0x17) & MASK
    return v ^ x


@cache
def expected_blocks():
    raw = payload()
    hashes = []
    for start in range(0, len(raw), BLOCK_BYTES):
        value = 2166136261
        for word, in struct.iter_unpack(">I", raw[start:start + BLOCK_BYTES]):
            value = ((value ^ word) * 16777619) & MASK
        hashes.append(value)
    return hashes


def decode(raw, profile):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} boot Count bytes, got {len(raw)}")
    words = iter(struct.unpack(f">{SIZE // 4}I", raw))

    def take(n):
        return [next(words) for _ in range(n)]

    def values(names):
        return dict(zip(names, take(len(names)), strict=True))

    magic, version, ready, failed, tv, threshold, iterations, blocks = take(8)
    if (magic, version, ready) != (0x42434e32, 1, 1):
        raise ValueError("Missing completed NTSC boot Count report")
    early = values(EARLY)
    points = {key: dict(count=take(2), **values(
        ("compare", "cause", "status", "control", "current", "intr", "v_sync",
         "h_sync", "mi", "mask", "pi"))) for key in SAMPLES}
    cpu, source = take(2)
    pi = take(4)
    waited, release = take(2)
    transfers = [dict(issue=take(2), raw=take(2), **values(
        ("mi", "status", "after_ack", "verified", "hash", "guards"))) for _ in range(BLOCKS)]
    return dict(sha256=sha256(raw).hexdigest(), profile=profile, failed=failed, tv=tv,
                threshold=threshold, iterations=iterations, blocks=blocks,
                early=early, samples=points, cpu_result=cpu, source=source,
                pi_config=pi, waited=waited, release=release, transfers=transfers)


def offset(later, earlier):
    return ((later - earlier + (1 << 31)) & MASK) - (1 << 31)


def difference(later, earlier):
    return [offset(later[0], earlier[1]), offset(later[1], earlier[0])]


def ordered(*values):
    return all(offset(b, a) >= 0 for a, b in zip(values, values[1:]))


def functional(report):
    issues = []
    if (report["failed"], report["tv"], report["threshold"], report["iterations"], report["blocks"]) != (
            0, 1, THRESHOLD, ITERATIONS, BLOCKS):
        issues.append(f"Setup {report['failed']:#x}, {report['blocks']}/{BLOCKS} PI blocks")
    if (report["cpu_result"] != expected_cpu()
            or not 0x10000000 <= report["source"] < 0x1fc00000 - 4 * BLOCK_BYTES
            or report["source"] & 1):
        issues.append("CPU result or PI source")
    samples = report["samples"]
    if not ordered(*(value for row in samples.values() for value in row["count"])):
        issues.append("ELF, CPU work and guard order")
    early = report["early"]
    profile = report["profile"]
    if profile == "prod":
        if early["stamp"] == STAMP:
            issues.append("Unexpected development record in production control")
    else:
        if (early["stamp"] != STAMP or not ordered(early["count"], early["count_end"], early["reset_before"])
                or not ordered(early["reset_after"], early["stage2_offer"], early["stage2_enter"],
                               samples["elf"]["count"][0])):
            issues.append("Missing or unordered development IPL3 observations")
        if profile == "reset" and not 0 <= early["reset_after"] < 1024:
            issues.append("Stage 1 Count restart")
        if profile == "retain" and not 0 < offset(early["reset_after"], early["reset_before"]) < 1024:
            issues.append("Uninterrupted Count across the Stage 1 reset slot")
    previous = samples["cpu_end"]["count"][1]
    for i, entry in enumerate(report["transfers"]):
        if (not ordered(previous, *entry["issue"], entry["raw"][1], entry["verified"])
                or not ordered(entry["issue"][0], *entry["raw"])
                or not entry["mi"] & 16 or entry["status"] & 15 != 8 or entry["after_ack"] & 16
                or entry["hash"] != expected_blocks()[i % 4] or entry["guards"]):
            issues.append(f"PI block {i + 1}: raw completion, ACK, data or guards")
        previous = entry["verified"]
    before = samples["before_guard"]["count"]
    waited = report["waited"]
    if (not ordered(previous, *before, report["release"], samples["after_guard"]["count"][0])
            or waited != (before[0] < THRESHOLD)
            or report["release"] < THRESHOLD
            or waited and report["release"] - THRESHOLD > 1024
            or not waited and report["release"] != before[1]):
        issues.append("Half-second guard decision or release")
    return issues


def summary(report):
    samples = report["samples"]
    before = samples["before_guard"]["count"]
    early = report["early"]
    pi = report["transfers"]
    services = [difference(event["raw"], event["issue"]) for event in pi]
    absolute = {}
    for name in ("elf", "cpu_begin", "cpu_end", "before_guard", "after_guard"):
        absolute[name] = samples[name]["count"]
    result = dict(
        elf_to_main=difference(samples["main"]["count"], samples["elf"]["count"]),
        cpu_work=difference(samples["cpu_end"]["count"], samples["cpu_begin"]["count"]),
        pi_total=difference([pi[-1]["verified"]] * 2, pi[0]["issue"]),
        pi_irq_per_block=[min(x[0] for x in services), max(x[1] for x in services)],
        elf_to_guard=difference(before, samples["elf"]["count"]),
        guard_margin=difference(before, [THRESHOLD] * 2),
        guard_wait=difference([report["release"]] * 2, before),
    )
    if early["stamp"] == STAMP:
        absolute.update(ipl3_first=[early["count"]] * 2, before_reset=[early["reset_before"]] * 2,
                        after_reset=[early["reset_after"]] * 2)
        result.update(early_scan=difference([early["count_end"]] * 2, [early["count"]] * 2),
                      payload_to_reset_slot=difference([early["reset_before"]] * 2, [early["count"]] * 2),
                      reset_slot_to_stage2_offer=difference([early["stage2_offer"]] * 2, [early["reset_after"]] * 2),
                      stage2_offer_to_entry=difference([early["stage2_enter"]] * 2, [early["stage2_offer"]] * 2),
                      stage2_entry_to_elf=difference(samples["elf"]["count"], [early["stage2_enter"]] * 2),
                      after_reset_slot_to_elf=difference(samples["elf"]["count"], [early["reset_after"]] * 2))
        if report["profile"] == "retain":
            result["first_payload_to_guard"] = difference(before, [early["count"]] * 2)
    return dict(absolute=absolute, intervals=result, decision="wait" if report["waited"] else "continue",
                pi_service_by_block=services)


def compare(report, references):
    actual = summary(report)
    refs = [summary(reference) for reference in references]
    grading = {}
    for group in ("absolute", "intervals"):
        grading[group] = {}
        for name, bounds in actual[group].items():
            measured = [r[group][name] for r in refs]
            reference = [min(x[0] for x in measured), max(x[1] for x in measured)]
            grading[group][name] = dict(physical=reference, signed=difference(bounds, reference),
                                        overlaps=reference[0] <= bounds[1] and bounds[0] <= reference[1])
    decisions = sorted({r["decision"] for r in refs})
    grading["guard"] = dict(physical=decisions, matches=actual["decision"] in decisions)
    return grading


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    p = actions.add_parser("payload")
    p.add_argument("output", type=Path)
    check = actions.add_parser("check")
    check.add_argument("profile", choices=PROFILES)
    check.add_argument("packet", type=Path)
    check.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    if args.action == "payload":
        args.output.write_bytes(payload())
        return 0
    try:
        report = decode(args.packet.read_bytes(), args.profile)
        errors = functional(report)
        result = dict(**report, functional_issues=errors)
        if not errors:
            result["summary"] = summary(report)
        refs = [decode(path.read_bytes(), args.profile) for path in args.reference]
        if any(functional(ref) or ref["source"] != report["source"] or ref["pi_config"] != report["pi_config"]
               for ref in refs):
            raise ValueError("Reference must pass functional checks and match PI setup and ROM layout")
        if refs and not errors:
            result["comparison"] = compare(report, refs)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
