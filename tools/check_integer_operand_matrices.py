#!/usr/bin/env python3
"""Decode IOM1 immediate ALU and fixed-shift observations."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("Truncated IOM1 header")
    magic, version, test_id, count, stride, complete = struct.unpack_from(">6I", data)
    if magic != 0x494f4d31 or version != 1 or stride != 152 or count > 1248:
        raise ValueError("Unsupported IOM1 packet")
    if len(data) != 88 + count * stride:
        raise ValueError("IOM1 packet length does not match its header")
    log = struct.unpack_from(">4I2Q4IQ2I", data, 24)
    samples = []
    for i in range(count):
        a = struct.unpack_from(">4I9Q4I4Q4I", data, 88 + i * stride)
        s = dict(zip(("instruction", "operand", "form", "delay", "input", "expected", "actual"), a))
        s.update(gpr=a[7:11], hi=a[11], lo=a[12])
        s["trap"] = dict(zip(("hits", "cause", "epc", "status", "badvaddr", "context",
                              "xcontext", "entryhi", "fcsr", "vector", "recovery",
                              "kernel_status"), a[13:]))
        samples.append(s)
    return {"id": test_id, "count": count, "complete": bool(complete), "checks": log[0],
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
    if args.check and (not result["complete"] or not result["checks"] or result["failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
