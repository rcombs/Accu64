#!/usr/bin/env python3
"""Check cached word-pair data, absolute Count and adjacent-minus-spaced timing."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

BASE = 0x80027480
STAMP, ALTERNATE = 0xa9517bcf, 0xc4382596
SAME_LINE, OTHER_LINE = 0x35bc7021, 0x274c153e
GUARD = 0x70bce625
HEADER, ROW = struct.Struct(">38I"), struct.Struct(">11I")
VISITS, SPACING = range(4), ("adjacent", "spaced")
# name, adjacent stall, both load witnesses, first and second-line words
CASES = (
    ("integer", False, STAMP, STAMP, BASE + 32, OTHER_LINE),
    ("lw_lw_split", False, BASE + 32, OTHER_LINE, BASE + 32, OTHER_LINE),
    ("lw_lw_line", False, BASE + 32, SAME_LINE, BASE + 32, OTHER_LINE),
    ("lw_lw_address", True, BASE + 32, OTHER_LINE, BASE + 32, OTHER_LINE),
    ("lw_sw_split", False, STAMP, OTHER_LINE, STAMP, OTHER_LINE),
    ("lw_sw_line", False, STAMP, SAME_LINE, STAMP, OTHER_LINE),
    ("lw_sw_word", False, STAMP, STAMP, ALTERNATE, OTHER_LINE),
    ("lw_sw_data", True, STAMP, OTHER_LINE, OTHER_LINE, OTHER_LINE),
    ("sw_lw_split", True, STAMP, OTHER_LINE, STAMP, OTHER_LINE),
    ("sw_lw_line", True, STAMP, SAME_LINE, STAMP, OTHER_LINE),
    ("sw_lw_word", True, STAMP, ALTERNATE, ALTERNATE, OTHER_LINE),
    ("sw_sw_split", True, STAMP, STAMP, STAMP, STAMP),
)
SAME_WORD_CASES = (
    ("nop_lw_word", False, STAMP, BASE + 32, BASE + 32, OTHER_LINE),
    ("lw_lw_word", False, BASE + 32, BASE + 32, BASE + 32, OTHER_LINE),
    ("lw_lw_word_bases", False, BASE + 32, BASE + 32, BASE + 32, OTHER_LINE),
)
ALL_CASES = CASES + SAME_WORD_CASES
DEVICE_FIELDS = ("sp", "dpc", "start", "end", "current", "clock", "busy", "pipe",
                 "ai_len", "ai_status", "pi", "si", "mi")


def devices(words):
    state = dict(zip(DEVICE_FIELDS, words, strict=True))
    if (state["sp"] & 0xd != 1 or state["dpc"] & 0x742 or state["ai_len"]
            or state["ai_status"] & 0xc0000000 or (state["pi"] | state["si"]) & 3):
        raise ValueError(f"Device active during the quiet test: {state}")
    return state


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Unexpected packet size {len(raw)}")
    magic, version, ready, failures, region, first, adjacent, second, completed, *rest = HEADER.unpack_from(raw)
    if magic != 0x43575031 or version not in (1, 2):
        raise ValueError("Unrecognized cached word-pair packet")
    cases = CASES if version == 1 else ALL_CASES
    rows_expected = len(VISITS) * len(cases) * len(SPACING)
    if len(raw) != HEADER.size + rows_expected * ROW.size:
        raise ValueError(f"Unexpected packet size {len(raw)}")
    if (ready, failures, region, completed) != (1, 0, 1, rows_expected):
        raise ValueError(f"Invalid setup {failures:#x}, {completed}/{rows_expected} rows")
    video = rest[:3]
    if first not in (BASE, 0x801a7480) or (adjacent, second) != (first + 4, first + 32) or video != [0, 0, 0x03ff0000]:
        raise ValueError("Cache placement or blank VI setup")
    before, after = devices(rest[3:16]), devices(rest[16:])
    if any(before[k] != after[k] for k in ("start", "end", "current")):
        raise ValueError("DPC command range changed")

    rows = {}
    for (visit, case, spacing), words in zip(product(VISITS, cases, SPACING), ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        name, _, *expected = case
        first_load, second_load, first_word, second_word = (second if v == BASE + 32 else v for v in expected)
        start, end, load_a, load_b, write_a, unchanged, write_b, guard_a, guard_b, cached, backing = words
        if ((load_a, load_b, write_a, unchanged, write_b, guard_a, guard_b, cached, backing) !=
                (first_load, second_load, first_word, SAME_LINE, second_word, GUARD ^ 2, GUARD ^ 9, 0, 0)):
            raise ValueError(f"{visit}/{name}/{spacing}: register, store, neighbor or backing witness")
        count = (end - start) & 0xffffffff
        if not 0 < count < 500:
            raise ValueError(f"{visit}/{name}/{spacing}: invalid Count interval {count}")
        rows[visit, name, spacing] = dict(stamps=[start, end], count=count, loads=[load_a, load_b],
                                         words=[write_a, unchanged, write_b], neighbors=[guard_a, guard_b])

    pairs = {}
    for name, *_ in cases:
        pairs[name] = []
        for visit in VISITS:
            a, b = (rows[visit, name, mode] for mode in SPACING)
            pairs[name].append(dict(visit=visit, adjacent=a, spaced=b,
                                    adjacent_minus_spaced=a["count"] - b["count"]))
    return dict(sha256=sha256(raw).hexdigest(), version=version, completed=completed,
                addresses=[first, adjacent, second],
                video=video, before=before, after=after, pairs=pairs)


def timing_issues(data, scope="all"):
    if scope == "same-word":
        cases = SAME_WORD_CASES
        if data["version"] == 1:
            raise ValueError("This packet predates the same-word load-pair scope")
    else:
        cases = ALL_CASES if scope == "all" and data["version"] == 2 else CASES
    issues = []
    for name, stall, *_ in cases:
        for row in data["pairs"][name]:
            shift = 32 if stall else 0
            a, b = (row[mode]["count"] for mode in SPACING)
            delta = row["adjacent_minus_spaced"]
            if not (128 + shift <= a <= 129 + shift and 128 <= b <= 129 and shift - 1 <= delta <= shift + 1):
                issues.append(dict(case=name, visit=row["visit"], adjacent=a, spaced=b, signed=delta))
    return issues


def compare(data, reference):
    return {name: [dict(visit=a["visit"], adjacent=a["adjacent"]["count"] - b["adjacent"]["count"],
                        spaced=a["spaced"]["count"] - b["spaced"]["count"],
                        contrast=a["adjacent_minus_spaced"] - b["adjacent_minus_spaced"])
                   for a, b in zip(rows, reference["pairs"][name], strict=True)]
            for name, rows in data["pairs"].items() if name in reference["pairs"]}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--against", type=Path, action="append", default=[])
    cli.add_argument("--scope", choices=("all", "original", "same-word"), default="all",
                     help="choose the timing cases to grade")
    cli.add_argument("--check-timing", action="store_true", help="require the qualified N64 Count bands")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["timing_scope"] = args.scope
        report["timing_issues"] = timing_issues(report, args.scope)
        report["against"] = {}
        for path in args.against:
            reference = decode(path.read_bytes())
            report["against"][reference["sha256"]] = compare(report, reference)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{report['completed']} functional arms, {len(report['timing_issues'])} "
              f"timing mismatches ({args.scope})")
        if args.check_timing and report["timing_issues"]:
            raise ValueError(str(report["timing_issues"]))
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
