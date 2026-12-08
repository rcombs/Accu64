#!/usr/bin/env python3
"""Decode independent automatic RDRAM MODE writes, read pairs and restoration."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

SLOTS = 4
PACKET_SIZES = {1: 6740, 2: 10484, 3: 15476}
APERTURES = ("original", "late_first", "early_read", "early_gate", "device_type", "uncached_ram")
MODE_BIT_28 = 1 << 28
AUTO, CURRENT = 0xc6000000, 0x00c0c0c0
MODE_BASE, STRIDE = 0xa3f0000c, 0x800
POSITIONS = (6, 14, 22, 7, 15, 23)
STATES = ("vi", "h_start", "beam", "ai_ctl", "ai_len", "ai_status", "sp_status",
          "full", "busy", "dp_status", "pi", "si", "refresh", "mi_mode", "mi_intr")


def code(raw):
    return sum(((raw >> pos) & 1) << k for k, pos in enumerate(POSITIONS))


def command(original, seed):
    return (original & ~CURRENT) | sum((((seed ^ 63) >> k) & 1) << pos
                                      for k, pos in enumerate(POSITIONS))


def plan(slot, restore):
    yield "blank", 0, True
    for visit in range(2):
        descending = bool(visit ^ (slot & 1))
        seeds = range(36, 25, -1) if descending else range(26, 37)
        for seed in seeds:
            yield "descending" if descending else "ascending", command(restore, seed), False
        yield "restore", restore, True
    for visit in range(2):
        prev = 34 if visit ^ (slot & 1) else 28
        yield "history_predecessor", command(restore, prev), False
        yield f"seed_31_after_{prev}", command(restore, 31), True
        yield "restore", restore, True


def settling_plan(slot, restore, version=2):
    yield "blank", 0, 1
    apertures = APERTURES if version == 3 else APERTURES[:4]
    arms = [(seed, aperture) for seed in (28, 34) for aperture in apertures]
    for visit in range(2):
        order = reversed(arms) if visit ^ (slot & 1) else arms
        for seed, aperture in order:
            yield "history_predecessor", command(restore, seed), 0
            yield (visit, seed, aperture), command(restore, 31), 1 + APERTURES.index(aperture)
            yield "restore", restore, 1


def distance(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    version = int.from_bytes(raw[4:8], "big")
    if len(raw) != PACKET_SIZES.get(version):
        raise ValueError(f"Unexpected MODE packet version {version}, size {len(raw)}")
    record_plan = plan if version == 1 else lambda slot, restore: settling_plan(slot, restore, version)
    words = iter(struct.unpack(f">{len(raw) // 4}I", raw))

    def take(n):
        return [next(words) for _ in range(n)]

    def unpack_row():
        cmd, delayed = take(2)
        write = take(2)
        roles = {
            0: ("read", "read", "unused"), 1: ("read", "read", "read"),
            2: ("unused", "read", "unused"), 3: ("read", "read", "unused"),
            4: ("gate_only", "read", "unused"), 5: ("device_type", "read", "unused"),
            6: ("uncached_ram", "read", "unused"),
        }.get(delayed, ("unused",) * 3)
        samples = []
        for role in roles:
            lo, hi, value = take(3)
            sample = dict(count=[lo, hi], raw=value, code=code(value), non_current=value & ~CURRENT)
            if version >= 2:
                sample.update(role=role, mode_bit_28=bool(value & MODE_BIT_28) if role == "read" else None,
                              other_mode_bits=value & ~(CURRENT | MODE_BIT_28) if role == "read" else None)
                if role != "read":
                    sample.update(code=None, non_current=None)
            samples.append(sample)
        row = dict(command=cmd, seed=(code(cmd) ^ 63) if cmd else None, delayed=delayed,
                   write=write, samples=samples)
        reads = [sample for sample, role in zip(samples, roles) if role == "read"]
        row["delta_from_command"] = [s["code"] - row["seed"] for s in reads] if cmd else None
        row["delta_from_first"] = [s["code"] - reads[0]["code"] for s in reads[1:]]
        row["since_write"] = [[distance(x, write[1]) for x in s["count"]] for s in reads]
        return row

    magic, version, ready, failed, tv, size, installed, tested = take(8)
    if magic != 0x52414d31 or ready != 1:
        raise ValueError("Missing completed automatic MODE report")
    before, after = (dict(zip(STATES, take(len(STATES)), strict=True)) for _ in range(2))
    original, restored = take(SLOTS), take(SLOTS)
    restore_errors, active_mi = take(2)
    absent = unpack_row()
    chips = []
    for slot in range(SLOTS):
        address, restore, errors = take(3)
        rows = []
        for arm, _, _ in record_plan(slot, restore):
            row = unpack_row()
            if isinstance(arm, tuple):
                visit, predecessor, aperture = arm
                row.update(schedule=aperture, visit=visit, predecessor=predecessor)
            else:
                row["schedule"] = arm
            rows.append(row)
        chips.append(dict(address=address, restore=restore, seed=code(restore) ^ 63,
                          scratch_errors=errors, rows=rows))
    result = dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, size=size,
                installed=installed, tested=tested, before=before, after=after,
                active_mi=active_mi, original_hash=original, restored_hash=restored,
                restore_errors=restore_errors, absent=absent, chips=chips)
    if version >= 2:
        result["version"] = version
    return result


def quiet(d):
    return (not d["vi"] and not d["ai_ctl"] & 1 and not d["ai_len"] and not d["ai_status"] & 0x80000000
            and d["sp_status"] & 0xd == 1 and not (d["full"] or d["busy"] or d["dp_status"] & 0x742)
            and not (d["pi"] | d["si"]) & 3 and d["refresh"] & 0x20000
            and not d["mi_mode"] & 0x300 and not d["mi_intr"] & 0x3f)


def valid_timing(row, delayed):
    a, b, c = row["samples"]
    # The apertures include MI upper-mode gating and the raw load.
    count = [*row["write"], *a["count"], *b["count"]]
    if delayed:
        count.extend(c["count"])
    if not all(0 <= distance(y, x) < 20000 for x, y in zip(count, count[1:])):
        return False
    if distance(a["count"][0], row["write"][1]) < 512:
        return False
    if delayed:
        return distance(c["count"][0], b["count"][1]) >= 4096
    return c["count"] == [0, 0] and c["raw"] == 0


def valid_settling_timing(row):
    aperture = row["delayed"]
    if aperture < 2:
        return valid_timing(row, bool(aperture))
    write_lo, write_hi = row["write"]
    early, late, unused = row["samples"]
    count = [write_lo, write_hi]
    if aperture != 2:
        count.extend(early["count"])
        if distance(early["count"][0], write_hi) < 512 or (aperture == 4 and early["raw"]):
            return False
    elif early["count"] != [0, 0] or early["raw"]:
        return False
    count.extend(late["count"])
    return (unused["count"] == [0, 0] and not unused["raw"]
            and 1024 <= distance(late["count"][0], write_hi) < 20000
            and all(distance(y, x) < 20000 for x, y in zip(count, count[1:])))


def functional(report):
    errors = []
    slots = report["size"] >> 21
    if (report["failed"] or report["tv"] != 1 or report["size"] not in (0x400000, 0x800000)
            or report["installed"] != (1 << slots) - 1 or report["tested"] != slots):
        return [f"Guest flags {report['failed']:#x}, RDRAM {report['size']:#x}, "
                f"{report['tested']}/{slots} devices"]
    before, after = report["before"], report["after"]
    if (not quiet(before) or not quiet(after) or before["mi_mode"] != after["mi_mode"]
            or report["active_mi"] != before["mi_mode"] & 0x7f
            or (before["refresh"] ^ after["refresh"]) & ~0x10000):
        errors.append("Quiet precondition, refresh context or restored MI mode")
    if report["restore_errors"] or report["original_hash"] != report["restored_hash"]:
        errors.append("Original scratch contents")
    absent = report["absent"]
    if absent["command"] or absent["delayed"] != 1 or not valid_timing(absent, True):
        errors.append("Unwritten absent-device control")
    version = report.get("version", 1)
    settling = version >= 2
    record_plan = plan if not settling else lambda slot, restore: settling_plan(slot, restore, version)
    for s, chip in enumerate(report["chips"][:slots]):
        if chip["address"] != MODE_BASE + s * STRIDE or chip["restore"] & ~CURRENT != AUTO:
            errors.append(f"Device {s}: address or original automatic command")
        if chip["scratch_errors"]:
            errors.append(f"Device {s}: RAM sentinel")
        for i, (row, (_, wanted, aperture)) in enumerate(
                zip(chip["rows"], record_plan(s, chip["restore"]), strict=True)):
            timing_ok = valid_settling_timing(row) if settling else valid_timing(row, aperture)
            if row["command"] != wanted or row["delayed"] != aperture or not timing_ok:
                errors.append(f"Device {s} row {i}: schedule or Count bracket")
            else:
                reads = ([sample for sample in row["samples"] if sample["role"] == "read"] if settling
                         else row["samples"][:2 + aperture])
                if any(not sample["raw"] & 0x02000000 for sample in reads):
                    errors.append(f"Device {s} row {i}: enabled MODE readback")
                if version == 3:
                    early = row["samples"][0]
                    sentinel = 0x83bdd47b ^ ((s + 1) * 0x12bda885) ^ 0x6bc93853
                    if early["role"] == "uncached_ram" and early["raw"] != sentinel:
                        errors.append(f"Device {s} row {i}: early RDRAM load did not return the sentinel")
    return errors


def sweep(report, seed=None):
    for chip in report["chips"][:report["tested"]]:
        for row in chip["rows"]:
            if row["schedule"] in ("ascending", "descending") and (seed is None or seed == row["seed"]):
                yield row


def summary(report):
    seeds = {}
    for seed in range(26, 37):
        groups = {}
        for schedule in ("ascending", "descending"):
            rows = [r for r in sweep(report, seed) if r["schedule"] == schedule]
            groups[schedule] = dict(
                pairs=[list(s["code"] for s in r["samples"][:2]) for r in rows],
                raw=[[s["raw"] for s in r["samples"][:2]] for r in rows],
                exact_pair_echo=sum(r["delta_from_command"] == [0, 0] for r in rows))
        seeds[seed] = groups
    return dict(seeds=seeds, sweep_pairs=sum(1 for _ in sweep(report)),
                sweep_echoes=sum(r["delta_from_command"] == [0, 0] for r in sweep(report)))


def compare(report, references):
    anchors = [seed for seed in range(26, 37) if all(
        all(all(r["delta_from_command"]) for r in sweep(ref, seed)) for ref in references)]
    # The reference chooses seeds whose two reads were independently distinct
    # from the submitted code throughout the cold sweeps. A later capture can
    # contain a coincidental match while demonstrating non-echo at that seed.
    echo_only = [seed for seed in anchors if all(
        r["delta_from_command"] == [0, 0] for r in sweep(report, seed))]
    return dict(qualified_non_echo_seeds=anchors, echo_only=echo_only)


def bracket_difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def settling_summary(report):
    pairs = []
    for chip in report["chips"][:report["tested"]]:
        arms = {(row["visit"], row["predecessor"], row["schedule"]): row
                for row in chip["rows"] if "visit" in row}
        for visit in range(2):
            for predecessor in (28, 34):
                late_rows = {name: arms[visit, predecessor, name] for name in APERTURES[1:]
                             if (visit, predecessor, name) in arms}
                late_codes = {name: row["samples"][1]["code"] for name, row in late_rows.items()}
                late_counts = {name: row["since_write"][-1] for name, row in late_rows.items()}
                early = arms[visit, predecessor, "original"]
                separate = arms[visit, 34, "original"]["samples"][0]["code"] - (
                    arms[visit, 28, "original"]["samples"][0]["code"])
                pair = dict(
                    selector=chip["address"], visit=visit, predecessor=predecessor,
                    original_codes=[s["code"] for s in early["samples"]],
                    original_apertures=early["since_write"],
                    original_first_code_after_34_minus_28=separate,
                    late_codes=late_codes, late_apertures=late_counts,
                    against_late_first={
                        arm: dict(code=late_codes[arm] - late_codes["late_first"],
                                  count=bracket_difference(aperture, late_counts["late_first"]))
                        for arm, aperture in late_counts.items() if arm != "late_first"
                    },
                    early_read_minus_late_first_codes=late_codes["early_read"] - late_codes["late_first"],
                    early_gate_minus_late_first_codes=late_codes["early_gate"] - late_codes["late_first"],
                    early_read_minus_late_first_count=bracket_difference(late_counts["early_read"],
                                                                        late_counts["late_first"]),
                    early_gate_minus_late_first_count=bracket_difference(late_counts["early_gate"],
                                                                        late_counts["late_first"]),
                )
                if report["version"] == 3:
                    for control in APERTURES[-2:]:
                        pair[control] = dict(
                            early_raw=late_rows[control]["samples"][0]["raw"],
                            early_aperture=[distance(x, late_rows[control]["write"][1])
                                            for x in late_rows[control]["samples"][0]["count"]],
                            minus_early_mode_code=late_codes[control] - late_codes["early_read"],
                            minus_early_mode_count=bracket_difference(late_counts[control],
                                                                      late_counts["early_read"]),
                        )
                pairs.append(pair)
    return pairs


def late_predecessor_pairs(cells):
    by_arm = {(row["selector"], row["visit"], row["predecessor"]): row for row in cells}
    pairs = []
    for lower in cells:
        if lower["predecessor"] != 28:
            continue
        selector, visit = lower["selector"], lower["visit"]
        higher = by_arm[selector, visit, 34]
        arms = {
            arm: dict(code=higher["late_codes"][arm] - code,
                      count=bracket_difference(higher["late_apertures"][arm],
                                               lower["late_apertures"][arm]))
            for arm, code in lower["late_codes"].items()
        }
        pairs.append(dict(selector=selector, visit=visit, after_34_minus_after_28=arms))
    return pairs


def settling_selectors(report):
    result = {}
    for chip in report["chips"][:report["tested"]]:
        tested = [row for row in chip["rows"] if "visit" in row]
        stable = [row["samples"][1] for row in tested if row["schedule"] == "early_read"]
        bits = {sample["mode_bit_28"] for row in tested for sample in row["samples"]
                if sample["role"] == "read"}
        found = dict(after_early_read=sorted({s["code"] for s in stable}), mode_bit_28=sorted(bits))
        if report["version"] == 3:
            for control in APERTURES[-2:]:
                found["after_" + control] = sorted({row["samples"][1]["code"] for row in tested
                                                   if row["schedule"] == control})
        result[chip["address"]] = found
    return result


def compare_settling(report, references):
    observed = settling_selectors(report)
    silicon = [settling_selectors(ref) for ref in references]
    results, issues = [], []
    for selector, found in observed.items():
        codes = sorted({code for boot in silicon for code in boot[selector]["after_early_read"]})
        bits = sorted({bit for boot in silicon for bit in boot[selector]["mode_bit_28"]})
        # Only qualify a compact, non-echo response and a unanimous raw bit.
        code_band = codes if codes[-1] - codes[0] <= 1 and 31 not in codes else None
        bit_value = bits[0] if len(bits) == 1 else None
        if not code_band or any(code not in code_band for code in found["after_early_read"]):
            issues.append(dict(selector=selector, field="response_after_early_read"))
        if bit_value is not None and found["mode_bit_28"] != [bit_value]:
            issues.append(dict(selector=selector, field="MODE bit 28"))
        match = dict(selector=selector, observed=found, hardware_codes=code_band, hardware_mode_bit_28=bit_value)
        if report["version"] == 3:
            match["hardware_alternate_reads"] = {}
            for control in APERTURES[-2:]:
                field = "after_" + control
                codes = sorted({code for boot in silicon for code in boot[selector][field]})
                # Keep the exact per-selector outcomes, including sparse residuals.
                # The alternate reads can leave 25 or 27 on the same selector.
                band = codes if 31 not in codes else None
                if not band or any(code not in band for code in found[field]):
                    issues.append(dict(selector=selector, field="response_" + field))
                match["hardware_alternate_reads"][control] = band
        results.append(match)
    return dict(selectors=results, readback_issues=issues)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-readback", action="store_true",
                        help="require the qualified non-echo seeds for the version 1 sweep")
    args = parser.parse_args()
    if args.check_readback and len(args.reference) < 2:
        parser.error("--check-readback needs at least two independent console packets")
    try:
        report = decode(args.packet.read_bytes())
        settling = report.get("version", 1) >= 2
        errors = functional(report)
        result = dict(**report, functional_issues=errors)
        references = [decode(p.read_bytes()) for p in args.reference]
        if any(functional(ref) or ref["installed"] != report["installed"]
               or ref.get("version") != report.get("version") for ref in references):
            raise ValueError("References must pass functional checks and match the packet version and devices")
        if args.check_readback and len({ref["sha256"] for ref in references}) < 2:
            raise ValueError("Reference packet captures must be distinct")
        if not errors:
            result["summary"] = settling_summary(report) if settling else summary(report)
            if settling:
                result["late_predecessor_pairs"] = late_predecessor_pairs(result["summary"])
            if references:
                compare_readback = compare_settling if settling else compare
                result["comparison"] = compare_readback(report, references)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    if errors or settling or not args.check_readback:
        return bool(errors)
    comparison = result["comparison"]
    return bool(comparison["echo_only"] or not comparison["qualified_non_echo_seeds"])


if __name__ == "__main__":
    raise SystemExit(main())
