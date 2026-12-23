#!/usr/bin/env python3
"""Decode VLR1 diagnostic snapshots and report the ROM's exact verdict."""

import argparse
import json
from pathlib import Path
import struct

SIZE = 3472
REGISTERS = ("ctrl", "origin", "width", "intr", "current", "burst", "vsync",
             "hsync", "leap", "h_video", "v_video", "v_burst", "x_scale",
             "y_scale", "test_addr")


def snapshot(slots):
    # Each group exposes two packed words, an auxiliary byte and a zero.
    payload = b"".join(struct.pack(">II", *slots[i:i+2]) for i in range(0, 128, 4))
    return {"slots": slots, "lower_hex": payload[:128].hex(), "upper_hex": payload[128:].hex()}


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError("Expected a 3472-byte VLR1 packet")
    words = struct.unpack(">868I", raw)
    magic, version, test_id, count = words[:4]
    if (magic, version) != (0x564C5231, 1) or not 2708 <= test_id <= 2719:
        raise ValueError("Unknown VI line-buffer packet")
    if count > 3 or words[18] != test_id:
        raise ValueError("Invalid VLR1 pass count or log identity")

    checks, failures, arm, field, actual, expected = struct.unpack_from(">4I2Q", raw, 16)
    passes = []
    for i in range(count):
        start = 434 + 144 * i
        registers = dict(zip(REGISTERS[:-1], words[start:start+14]))
        passes.append(dict(registers=registers, started=words[start+14],
                           completed=words[start+15], line=snapshot(words[start+16:start+144])))
    return dict(version=version, id=test_id, checks=checks, failures=failures,
                first_failure=dict(arm=arm, field=field, actual=actual, expected=expected)
                if failures else None, elapsed_count=words[19],
                saved=dict(zip(REGISTERS, words[20:35])),
                restored=dict(zip(REGISTERS, words[35:50])),
                original=snapshot(words[50:178]), seeded=snapshot(words[178:306]),
                restored_line=snapshot(words[306:434]), passes=passes,
                owned=words[-2], complete=words[-1])


def passed(packet):
    required = 2 if packet["id"] in (2708, 2709) else 3
    return (packet["complete"] == 1 and not packet["owned"] and
            packet["checks"] == 271 + 144 * required and not packet["failures"] and
            len(packet["passes"]) == required and
            all(p["started"] == p["completed"] == 1 for p in packet["passes"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    try:
        result = decode(args.capture.read_bytes())
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))
    if args.check and not passed(result):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
