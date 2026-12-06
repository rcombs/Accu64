#!/usr/bin/env python3
"""Decode a cold pre-runtime RDRAM capture and verify its transport controls."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

MAGIC = 0x42524431
REPORT_BASE = 0x003e0000
CONTROL = 0x0036d000
ADDRESSES = (0x00181000, 0x00367000, 0x0036a000, 0x0036c000)
PAGE_BYTES = 4096
ANCHOR = 0x0036ad74
WORD_ADDRESSES = (ANCHOR, 0x0036cd34)
HEADER = struct.Struct(">19I")
PAGE = struct.Struct(">4I")
SIZE = HEADER.size + len(ADDRESSES) * (PAGE.size + PAGE_BYTES)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (MAGIC, 1, 1):
        raise ValueError("Missing completed Stage 1 snapshot")
    pages = {}
    observed_words = {}
    for i, expected in enumerate(ADDRESSES):
        start = HEADER.size + i * (PAGE.size + PAGE_BYTES)
        address, count_start, count_end, after_clear = PAGE.unpack_from(raw, start)
        if address != expected:
            raise ValueError(f"Unexpected page at {address:#08x}, expected {expected:#08x}")
        data = raw[start + PAGE.size:start + PAGE.size + PAGE_BYTES]
        words = struct.unpack(">2048H", data)
        counts = {f"{word:04x}": words.count(word) for word in (0, 0xff00, 0x00ff, 0xffff)}
        counts["other"] = len(words) - sum(counts.values())
        for word_address in WORD_ADDRESSES:
            if address <= word_address < address + PAGE_BYTES:
                word, = struct.unpack_from(">I", data, word_address - address)
                observed_words[f"{word_address:06x}"] = f"{word:08x}"
        pages[f"{address:06x}"] = dict(
            sha256=hashlib.sha256(data).hexdigest(), halfword_counts=counts,
            before_clear_nonzero_halfwords=len(words) - counts["0000"],
            after_clear_or=f"{after_clear:08x}", count=[count_start, count_end],
            count_span=(count_end - count_start) & 0xffffffff)
    return dict(
        packet_sha256=hashlib.sha256(raw).hexdigest(),
        memory_size=h[3], ri_select_at_stage1=h[4], ri_select_at_capture=h[5],
        capture_path="inherited_mapping" if h[4] else "after_sdk_calibration",
        entry_count=h[6], entry_flags=f"{h[7]:08x}",
        tv_type=h[7] >> 16 & 0xff, pif_reset_type=h[7] >> 8 & 0xff,
        stage1_image=[f"{w:08x}" for w in h[8:10]],
        initialized_control=dict(address=f"{CONTROL:06x}", before_clear=[f"{w:08x}" for w in h[10:12]],
                                 after_clear=[f"{w:08x}" for w in h[17:19]]),
        runtime_memory_size=h[12], runtime_flags=f"{h[13]:08x}",
        elf_image=dict(address=f"{h[14]:06x}", words=[f"{w:08x}" for w in h[15:17]]),
        report_address=f"{REPORT_BASE:06x}",
        anchor=dict(address=f"{ANCHOR:06x}", word=observed_words[f"{ANCHOR:06x}"]),
        observed_words=observed_words, pages=pages)


def verify(data):
    failures = []
    if (data["memory_size"] not in (0x400000, 0x800000)
            or data["runtime_memory_size"] != data["memory_size"]
            or data["ri_select_at_capture"] == 0 or data["entry_flags"] != data["runtime_flags"]):
        failures.append("RDRAM mapping or boot flags")
    if data["stage1_image"] != ["204c6962", "64726167"]:
        failures.append("Trampoline-loaded DMEM image")
    elf = data["elf_image"]
    if not 0x400 <= int(elf["address"], 16) <= ADDRESSES[0] - 8 or elf["words"] != ["3cb7d2a1", "c3482d5e"]:
        failures.append("Runtime ELF image")
    control = data["initialized_control"]
    if control["before_clear"] != ["96e1025b", "691efda4"] or control["after_clear"] != ["00000000"] * 2:
        failures.append("Disjoint initialized RDRAM control")
    for address, page in data["pages"].items():
        if not page["count_span"]:
            failures.append(f"{address} capture bracket")
        if page["after_clear_or"] != "00000000":
            failures.append(f"{address} SDK clear control")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true",
                        help="verify mapping, image, initialized-word and SDK-clear controls")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        data["control_failures"] = verify(data)
        if args.check and data["control_failures"]:
            raise ValueError("\n".join(data["control_failures"]))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
