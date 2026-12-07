#!/usr/bin/env python3
"""Decode independent automatic RDRAM MODE writes, read pairs and restoration."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

SLOTS, ROWS, SIZE = 4, 31, 6740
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


def distance(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} MODE bytes, got {len(raw)}")
    words = iter(struct.unpack(f">{SIZE // 4}I", raw))

    def take(n):
        return [next(words) for _ in range(n)]

    def unpack_row():
        cmd, delayed = take(2)
        write = take(2)
        samples = []
        for _ in range(3):
            lo, hi, value = take(3)
            samples.append(dict(count=[lo, hi], raw=value, code=code(value), non_current=value & ~CURRENT))
        row = dict(command=cmd, seed=(code(cmd) ^ 63) if cmd else None, delayed=delayed,
                   write=write, samples=samples)
        if delayed in (0, 1):
            captured = samples[:2 + delayed]
            row["delta_from_command"] = [s["code"] - row["seed"] for s in captured] if cmd else None
            row["delta_from_first"] = [s["code"] - captured[0]["code"] for s in captured[1:]]
            row["since_write"] = [[distance(x, write[1]) for x in s["count"]] for s in captured]
        return row

    magic, version, ready, failed, tv, size, installed, tested = take(8)
    if (magic, version, ready) != (0x52414d31, 1, 1):
        raise ValueError("Missing completed automatic MODE report")
    before, after = (dict(zip(STATES, take(len(STATES)), strict=True)) for _ in range(2))
    original, restored = take(SLOTS), take(SLOTS)
    restore_errors, active_mi = take(2)
    absent = unpack_row()
    chips = []
    for slot in range(SLOTS):
        address, restore, errors = take(3)
        rows = [dict(unpack_row(), schedule=arm) for arm, _, _ in plan(slot, restore)]
        chips.append(dict(address=address, restore=restore, seed=code(restore) ^ 63,
                          scratch_errors=errors, rows=rows))
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, size=size,
                installed=installed, tested=tested, before=before, after=after,
                active_mi=active_mi, original_hash=original, restored_hash=restored,
                restore_errors=restore_errors, absent=absent, chips=chips)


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
    for s, chip in enumerate(report["chips"][:slots]):
        if chip["address"] != MODE_BASE + s * STRIDE or chip["restore"] & ~CURRENT != AUTO:
            errors.append(f"Device {s}: address or original automatic command")
        if chip["scratch_errors"]:
            errors.append(f"Device {s}: RAM sentinel")
        for i, (row, (_, wanted, delayed)) in enumerate(zip(chip["rows"], plan(s, chip["restore"]), strict=True)):
            if row["command"] != wanted or row["delayed"] != delayed or not valid_timing(row, delayed):
                errors.append(f"Device {s} row {i}: schedule or Count bracket")
            elif any(not sample["raw"] & 0x02000000 for sample in row["samples"][:2 + delayed]):
                errors.append(f"Device {s} row {i}: enabled MODE readback")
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-readback", action="store_true")
    args = parser.parse_args()
    if args.check_readback and len(args.reference) < 2:
        parser.error("--check-readback needs at least two independent console packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        result = dict(**report, functional_issues=errors)
        references = [decode(p.read_bytes()) for p in args.reference]
        if any(functional(ref) or ref["installed"] != report["installed"] for ref in references):
            raise ValueError("References must pass functional checks and match the installed devices")
        if args.check_readback and len({ref["sha256"] for ref in references}) < 2:
            raise ValueError("Reference packet captures must be distinct")
        if not errors:
            result["summary"] = summary(report)
            if references:
                result["comparison"] = compare(report, references)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(errors or args.check_readback and (
        result["comparison"]["echo_only"] or not result["comparison"]["qualified_non_echo_seeds"]))


if __name__ == "__main__":
    raise SystemExit(main())
