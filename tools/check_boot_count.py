#!/usr/bin/env python3
"""Build the private PI source and compare NTSC boot Count qualifications."""

import argparse
import json
from pathlib import Path
import struct

IPL3_RESET_FAILURE = 1 << 3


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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = check_suite(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))
    return bool(report["functional_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
