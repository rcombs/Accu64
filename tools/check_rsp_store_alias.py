#!/usr/bin/env python3
"""Check Accu64 #233 USB witnesses against the archived N64 store matrix."""

import argparse
from pathlib import Path

REFERENCE = Path(__file__).resolve().parents[1] / "tests/fixtures/rsp-scalar-store-n64.txt"
REFERENCE_ADDRESSES = (0x3A0, 0x3A1, 0x3A2, 0x3A3, 0xFFF)
REFERENCE_SOURCE = 0x79A4B1E6
SENTINELS = (0x13579BDF, 0x20468ACE, 0xEFCDAB89, 0x76543210)
SOURCE = 0xA1B2C3D4
ARMS = (
    (0, 0x250), (0x28, 0x250), (0x29, 0x250), (0x2B, 0x250),
    (0x2A, 0x250), (0x2C, 0x250), (0x2D, 0x250), (0x2E, 0x250), (0x2F, 0x250),
    (0x2B, 0x253), (0x2F, 0x253), (0x2B, 0xFFF), (0x2F, 0xFFF),
)


def footprint(words, address, source, width):
    data = bytearray(b"".join(word.to_bytes(4, "big") for word in words))
    offset = 4 + (address & 3)
    data[offset:offset + width] = source.to_bytes(4, "big")[4 - width:]
    return tuple(int.from_bytes(data[i:i + 4], "big") for i in range(0, 16, 4))


def reference_widths(path=REFERENCE):
    """Identify each opcode's width across all archived alignments."""
    records = [line for line in path.read_text().splitlines() if line and not line.startswith("#")]
    majors = range(0x28, 0x30)
    if len(records) != len(majors) * len(REFERENCE_ADDRESSES):
        raise ValueError("Archived store matrix is incomplete")
    widths = {}
    for major in majors:
        start = (major - majors.start) * len(REFERENCE_ADDRESSES)
        candidates = {1, 2, 4}
        for i, expected_address in enumerate(REFERENCE_ADDRESSES):
            op, address, rt, rs, pc, status, mi, *after = (int(value, 16) for value in records[start + i].split())
            # The archived RSP program uses r13, r9 and the signed offset -0x73.
            if (op != (major << 26 | 13 << 21 | 9 << 16 | 0xFF8D) or
                    address != expected_address or rs != 0x76540000 + address + 0x73 or
                    (rs - 0x73) & 0xFFF != address or
                    (rt, pc, status, mi) != (REFERENCE_SOURCE, 0x30, 0x43, 1)):
                raise ValueError(f"Archived opcode {major:02X} at {expected_address:03X} has invalid witnesses")
            block = address >> 2
            indices = ((block - 1 + word) & 0x3FF for word in range(4))
            before = tuple(0x9563CC87 ^ ((word * 0x04114011) & 0xFFFFFFFF) for word in indices)
            candidates = {w for w in candidates if footprint(before, address, rt, w) == tuple(after)}
        if len(candidates) != 1:
            raise ValueError(f"Archived opcode {major:02X} has no unique store width")
        widths[major] = candidates.pop()
    return widths


def check_capture(text, widths):
    """Check each complete #233 measurement in a USB transcript."""
    count = 0
    for line in text.splitlines():
        if not line.startswith("ACCU64/1 RSPSTORE "):
            continue
        _, _, test, arm, *fields = line.split()
        index = count % len(ARMS)
        major, expected_address = ARMS[index]
        instruction, address, status, pc, mi, ack, tag, *after = (int(value, 16) for value in fields)
        expected_instruction = major << 26 | 0x00410010 if major else 0
        if (test, arm, instruction, address) != ("233", str(index), expected_instruction, expected_address):
            raise ValueError(f"Unexpected #233 arm {arm} at record {count}")
        if status & 0x4F != 0x43 or pc != 0x53C or not mi & 1 or ack & 1 or tag != 0x5C39:
            raise ValueError(f"Opcode {major:02X} at {address:03X} missed the tagged BREAK or ACK")
        if tuple(after) != footprint(SENTINELS, address, SOURCE, widths[major] if major else 0):
            raise ValueError(f"Opcode {major:02X} at {address:03X} disagrees with the archived store footprint")
        count += 1
    if not count or count % len(ARMS):
        raise ValueError("No complete #233 measurement")
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+")
    args = parser.parse_args()
    try:
        widths = reference_widths()
        for path in args.captures:
            count = check_capture(path.read_text(), widths)
            print(f"{path} verified {count} #233 arms against the archived N64 store matrix")
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")


if __name__ == "__main__":
    main()
