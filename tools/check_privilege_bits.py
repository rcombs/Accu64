#!/usr/bin/env python3
"""Decode PVB1 raw CPU privilege observations (not executable code)."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("PVB1 header is truncated")
    magic, version, test_id, count, stride, complete = struct.unpack_from(">6I", data)
    if magic != 0x50564231 or version != 1 or stride != 104 or count > 64:
        raise ValueError("Unsupported PVB1 header")
    if len(data) != 88 + count * stride:
        raise ValueError("PVB1 sample length does not match its header")
    log = struct.unpack_from(">4I2Q4IQ2I", data, 24)
    samples = []
    for index in range(count):
        fields = struct.unpack_from(">3Q4I4I4Q4I", data, 88 + index * stride)
        samples.append(dict(zip(
            ("address", "mapped_entryhi", "value", "returned_status", "mode", "selector",
             "expected_exception", "hits", "cause", "epc", "status", "badvaddr", "context",
             "xcontext", "entryhi", "fcsr", "vector", "recovery", "kernel_status"), fields)))
    return {"id": test_id, "complete": bool(complete), "checks": log[0], "failures": log[1],
            "first_failure": {"arm": log[2], "field": log[3], "actual": log[4],
                              "expected": log[5]}, "elapsed_count": log[-1], "samples": samples}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    result = decode(args.capture.read_bytes())
    print(json.dumps(result, indent=2))
    if args.check and (not result["complete"] or not result["checks"] or result["failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
