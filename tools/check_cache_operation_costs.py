#!/usr/bin/env python3
"""Decode COT1 serialized CACHE issue and TagLo-use measurements."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("Truncated COT1 header")
    h = struct.unpack_from(">22I", data)
    magic, version, test_id, count, stride, complete, flags, elapsed = h[:8]
    capacity = {1: 144, 2: 180}.get(version, 0)
    if magic != 0x434f5431 or not capacity or stride != 96 or count > capacity:
        raise ValueError("Unsupported COT1 header")
    if len(data) != 88 + capacity * stride:
        raise ValueError("COT1 packet length does not match its ABI")
    rows = []
    for i in range(count):
        a = struct.unpack_from(">24I", data, 88 + i * stride)
        s = dict(zip(("visit", "kind", "operations", "gap", "phase", "enabled", "clocks", "flags"), a))
        costs = (6, 7, 7, 6) if version == 1 else (6, 7, 5, 6, 7)
        if s["kind"] >= len(costs):
            raise ValueError("Unknown CACHE shape")
        expected = 65 + (costs[s["kind"]] - 1) * s["operations"]
        s.update(stamps=a[8:14], pre=a[14:16], post=a[16:18], consumed=a[18],
                 final_tag=a[19], origin=a[20], backing=a[21:23], done=a[23],
                 expected_clocks=expected, timing_passed=s["clocks"] == expected)
        rows.append(s)
    return {"id": test_id, "complete": bool(complete), "flags": flags, "count": count,
            "expected_samples": 180 if version == 2 and test_id == 1668 else 144,
            "elapsed_count": elapsed, "code": h[8], "target": h[9], "saved_tags": h[10:12],
            "before": h[12:17], "after": h[17:22], "samples": rows,
            "timing_failures": sum(not s["timing_passed"] for s in rows)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.capture.read_bytes())
    print(json.dumps(result, indent=2))
    if args.check and (not result["complete"] or result["count"] != result["expected_samples"] or result["flags"] or result["timing_failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
