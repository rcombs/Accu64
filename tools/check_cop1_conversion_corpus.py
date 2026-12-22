#!/usr/bin/env python3
"""Decode CVC1 fixed COP1 conversion observations and the ROM's verdict."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("Truncated CVC1 header")
    magic, version, test_id, count, stride, complete = struct.unpack_from(">6I", data)
    if magic != 0x43564331 or version != 1 or stride != 112 or count > 512 or len(data) != 57432:
        raise ValueError("Unsupported CVC1 packet or length")
    log = struct.unpack_from(">4I2Q4IQ2I", data, 24)
    samples = []
    for i in range(count):
        a = struct.unpack_from(">4Q4I4I4Q4I", data, 88 + i * stride)
        s = dict(zip(("input", "expected", "actual", "source_after", "expected_fcsr",
                      "actual_fcsr", "delay", "alias"), a))
        s["trap"] = dict(zip(("hits", "cause", "epc", "status", "badvaddr", "context",
                              "xcontext", "entryhi", "fcsr", "vector", "recovery",
                              "kernel_status"), a[8:]))
        samples.append(s)
    return {"id": test_id, "complete": bool(complete), "count": count, "checks": log[0],
            "failures": log[1], "first_failure": {"arm": log[2], "field": log[3],
                                                   "actual": log[4], "expected": log[5]},
            "elapsed_count": log[-1], "samples": samples}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.capture.read_bytes())
    print(json.dumps(result, indent=2))
    if args.check and (not result["complete"] or result["count"] != 512 or not result["checks"] or result["failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
