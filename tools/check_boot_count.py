#!/usr/bin/env python3
"""Decode #1355 runtime Count and cold loader transport observations."""

import argparse
import json
from pathlib import Path
import struct

IPL3_RESET_FAILURE = 1 << 3
TRANSPORT_MAGIC = 0x42555431
TRANSPORT_PROFILES = {3: "print", 4: "no-print"}
TRANSPORT_PIPES = ("none", "ISViewer", "64drive", "SummerCart64", "iQue")


def check_suite(raw):
    if len(raw) != 21 * 4:
        raise ValueError("Wrong size for integrated Count report")
    words = struct.unpack(">21I", raw)
    magic, version, failed, elf_count, deadline = words[:5]
    if (magic, version, deadline) != (0x41434354, 1, 4096):
        raise ValueError("Missing integrated Count report")
    names = ("magic", "first", "before_reset", "after_reset", "stage2_offer", "stage2_entry")
    ipl3 = dict(zip(names, words[5:11], strict=True)) if words[5] else None
    names = ("before", "after", "guard", "released", "waited")
    reset = dict(zip(names, words[11:16], strict=True))
    retain = dict(zip(names, words[16:], strict=True))
    issues = []
    if failed & ~IPL3_RESET_FAILURE or not (8192 <= reset["before"] < 9216 and
                      0 <= reset["after"] <= reset["guard"] < deadline <= reset["released"] < deadline + 1024
                      and reset["after"] < 1024 and reset["waited"] == 1):
        issues.append("Write-zero Count and deadline arm")
    if not (8192 <= retain["before"] < 9216 and retain["before"] <= retain["after"]
            <= retain["guard"] == retain["released"] and retain["after"] - retain["before"] < 1024
            and retain["waited"] == 0):
        issues.append("Retained Count and deadline arm")
    if failed & IPL3_RESET_FAILURE:
        issues.append("Cold NTSC IPL3 Count ledger")
    return dict(elf_count=elf_count, ipl3=ipl3, deadline=deadline, reset=reset, retain=retain,
                failed=failed, functional_issues=issues)


def check_transport(raw):
    header_bytes, count_bytes = 12, 84
    fields = ("magic", "profile", "select_before", "select_after", "stamp_before", "stamp_after",
              "pi_before", "pi_after", "before_init", "after_init", "before_print", "after_print",
              "finished", "pipe", "init_pc", "wrapper_pc", "print_target", "sham_target",
              "dom1_lat", "dom1_pwd", "dom1_pgs", "dom1_rls", "dom2_lat", "dom2_pwd", "dom2_pgs", "dom2_rls")
    transport_layout = struct.Struct(f">{len(fields)}I")
    tail = header_bytes + count_bytes
    if len(raw) != tail + transport_layout.size:
        raise ValueError("Wrong size for boot transport report")
    magic, version, failed = struct.unpack_from(">3I", raw)
    stamps = dict(zip(fields, transport_layout.unpack_from(raw, tail), strict=True))
    if (magic, version, stamps["magic"]) != (TRANSPORT_MAGIC, 1, TRANSPORT_MAGIC):
        raise ValueError("Missing boot transport report")
    if stamps["profile"] not in TRANSPORT_PROFILES or stamps["pipe"] >= len(TRANSPORT_PIPES):
        raise ValueError("Invalid boot transport selector or pipe")
    report = check_suite(raw[header_bytes:tail])
    if report["ipl3"] is None:
        raise ValueError("Boot transport report lacks the original IPL3 stamps")

    spans = (
        ("entry_to_select", report["ipl3"]["first"], stamps["select_before"]),
        ("select", stamps["select_before"], stamps["select_after"]),
        ("select_to_stamp", stamps["select_after"], stamps["stamp_before"]),
        ("adjacent_stamps", stamps["stamp_before"], stamps["stamp_after"]),
        ("stamp_to_pi", stamps["stamp_after"], stamps["pi_before"]),
        ("pi_snapshot", stamps["pi_before"], stamps["pi_after"]),
        ("pi_to_init", stamps["pi_after"], stamps["before_init"]),
        ("usb_init", stamps["before_init"], stamps["after_init"]),
        ("init_to_print", stamps["after_init"], stamps["before_print"]),
        ("banner_call", stamps["before_print"], stamps["after_print"]),
        ("record_after_banner", stamps["after_print"], stamps["finished"]),
        ("return_to_reset", stamps["finished"], report["ipl3"]["before_reset"]),
    )
    intervals = {name: (end - begin) & 0xffffffff for name, begin, end in spans}
    total = sum(intervals.values())
    if failed or any(span > 0x7fffffff for span in intervals.values()):
        report["functional_issues"].append("Cold IPL3 transport ledger")
    if (stamps["print_target"] == stamps["sham_target"]) != (stamps["profile"] == 4):
        report["functional_issues"].append("Banner target does not match the selected scope")
    return dict(report, transport=stamps, scope=TRANSPORT_PROFILES[stamps["profile"]],
                pipe=TRANSPORT_PIPES[stamps["pipe"]], transport_failed=failed,
                intervals_count=intervals, first_to_reset_count=total,
                outside_calls_count=total - intervals["usb_init"] - intervals["banner_call"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        report = check_transport(raw) if raw.startswith(b"BUT1") else check_suite(raw)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))
    return bool(report["functional_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
