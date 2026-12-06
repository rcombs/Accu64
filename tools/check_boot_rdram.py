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
EXPANSION_ADDRESSES = (0x005345a0, 0x005355a0)
ANCHOR = 0x0036ad74
DONOR_ADDRESSES = (0x003675f4, 0x003695ec, 0x0036b5e4)
PAGE_WORD_ADDRESSES = (ANCHOR, 0x0036cd34, DONOR_ADDRESSES[0])
HEADER = struct.Struct(">19I")
PAGE = struct.Struct(">4I")
DONORS = struct.Struct(">8I")
SUMMARY_ADDRESSES = (0x00362e40, 0x00376d74)
SUMMARY = struct.Struct(">6I")
PAGE_PACKET_SIZE = HEADER.size + len(ADDRESSES) * (PAGE.size + PAGE_BYTES)
DONOR_PACKET_SIZE = PAGE_PACKET_SIZE + DONORS.size
SUMMARY_PACKET_SIZE = DONOR_PACKET_SIZE + len(SUMMARY_ADDRESSES) * SUMMARY.size
PACKET_SIZES = {
    1: PAGE_PACKET_SIZE,
    2: DONOR_PACKET_SIZE,
    3: SUMMARY_PACKET_SIZE,
    4: SUMMARY_PACKET_SIZE + len(EXPANSION_ADDRESSES) * (PAGE.size + PAGE_BYTES),
}


def bit_distance(left, right):
    return sum((a ^ b).bit_count() for a, b in zip(left, right, strict=True))


def read_expansion(raw, memory_size):
    """Summarize the same-offset bytes while retaining the complete packet."""
    tail = raw[SUMMARY_PACKET_SIZE:]
    if memory_size < 0x800000:
        if any(tail):
            raise ValueError("Unexpected Expansion Pak samples on a base-memory boot")
        return dict(sampled=False, rows={})
    rows = {}
    contents = []
    for i, expected in enumerate(EXPANSION_ADDRESSES):
        offset = i * (PAGE.size + PAGE_BYTES)
        address, count_start, count_end, after_clear = PAGE.unpack_from(tail, offset)
        if address != expected:
            raise ValueError(f"Unexpected Expansion Pak window at {address:#08x}, expected {expected:#08x}")
        data = tail[offset + PAGE.size:offset + PAGE.size + PAGE_BYTES]
        contents.append(data)
        rows[f"{address:06x}"] = dict(
            length=len(data), sha256=hashlib.sha256(data).hexdigest(),
            first_word=data[:4].hex(), last_word=data[-4:].hex(),
            nonzero_bytes=len(data) - data.count(0),
            one_bits=sum(byte.bit_count() for byte in data), after_clear_or=f"{after_clear:08x}",
            count=[count_start, count_end], count_span=(count_end - count_start) & 0xffffffff)
    return dict(sampled=True, rows=rows, comparable_bits=PAGE_BYTES * 8,
                adjacent_differing_bits=bit_distance(*contents))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated Stage 1 snapshot header")
    h = HEADER.unpack_from(raw)
    magic, version, ready = h[:3]
    if magic != MAGIC or version not in PACKET_SIZES or ready != 1:
        raise ValueError("Missing completed Stage 1 snapshot")
    if len(raw) != PACKET_SIZES[version]:
        raise ValueError(f"Expected {PACKET_SIZES[version]} bytes for version {version}, got {len(raw)}")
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
        for word_address in PAGE_WORD_ADDRESSES:
            if address <= word_address < address + PAGE_BYTES:
                word, = struct.unpack_from(">I", data, word_address - address)
                observed_words[f"{word_address:06x}"] = f"{word:08x}"
        pages[f"{address:06x}"] = dict(
            sha256=hashlib.sha256(data).hexdigest(), halfword_counts=counts,
            before_clear_nonzero_halfwords=len(words) - counts["0000"],
            after_clear_or=f"{after_clear:08x}", count=[count_start, count_end],
            count_span=(count_end - count_start) & 0xffffffff)
    result = dict(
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
    if version >= 2:
        count_start, count_end, *words = DONORS.unpack_from(raw, PAGE_PACKET_SIZE)
        keys = [f"{address:06x}" for address in DONOR_ADDRESSES]
        before = dict(zip(keys, (f"{word:08x}" for word in words[:len(keys)]), strict=True))
        after = dict(zip(keys, (f"{word:08x}" for word in words[len(keys):]), strict=True))
        result["donor_sample"] = dict(count=[count_start, count_end],
                                      count_span=(count_end - count_start) & 0xffffffff,
                                      before_clear=before, after_clear=after,
                                      later_page_word_3675f4=observed_words[keys[0]])
        observed_words.update(before)
    if version >= 3:
        summaries = {}
        for i, expected in enumerate(SUMMARY_ADDRESSES):
            offset = DONOR_PACKET_SIZE + i * SUMMARY.size
            address, count_start, count_end, word, nonzero, after_clear = SUMMARY.unpack_from(raw, offset)
            if address != expected:
                raise ValueError(f"Unexpected summary at {address:#08x}, expected {expected:#08x}")
            page_address = address & ~(PAGE_BYTES - 1)
            key = f"{address:06x}"
            observed_words[key] = f"{word:08x}"
            summaries[f"{page_address:06x}"] = dict(
                word_address=key, before_clear_nonzero_halfwords=nonzero,
                after_clear_or=f"{after_clear:08x}", count=[count_start, count_end],
                count_span=(count_end - count_start) & 0xffffffff)
        result["page_summaries"] = summaries
    if version >= 4:
        result["expansion"] = read_expansion(raw, h[3])
    return result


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
    if donors := data.get("donor_sample"):
        if not donors["count_span"]:
            failures.append("Donor-word capture bracket")
        if any(word != "00000000" for word in donors["after_clear"].values()):
            failures.append("Donor-word SDK clear control")
    for address, page in data.get("page_summaries", {}).items():
        if not page["count_span"]:
            failures.append(f"{address} summary capture bracket")
        word = int(data["observed_words"][page["word_address"]], 16)
        word_nonzero = int(word >> 16 != 0) + int(word & 0xffff != 0)
        page_nonzero = page["before_clear_nonzero_halfwords"]
        if not word_nonzero <= page_nonzero <= PAGE_BYTES // 2 - (2 - word_nonzero):
            failures.append(f"{address} summary halfword count")
        if page["after_clear_or"] != "00000000":
            failures.append(f"{address} summary SDK clear control")
    for address, window in data.get("expansion", {}).get("rows", {}).items():
        if not window["count_span"]:
            failures.append(f"{address} Expansion Pak capture bracket")
        if window["after_clear_or"] != "00000000":
            failures.append(f"{address} Expansion Pak SDK clear control")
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
