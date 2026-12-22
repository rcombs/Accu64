#!/usr/bin/env python3
"""Decode NEC1 ERET and nested synchronous-exception observations."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("NEC1 header is truncated")
    magic, version, test_id, count, stride, complete = struct.unpack_from(">6I", data)
    if magic != 0x4e454331 or version != 1 or stride != 112 or count > 64:
        raise ValueError("Unsupported NEC1 header")
    if len(data) != 88 + count * stride:
        raise ValueError("NEC1 sample length does not match its header")
    log = struct.unpack_from(">4I2Q4IQ2I", data, 24)
    names = ("outer", "inner", "trap_word", "input_status", "before_status", "after_status",
             "exception", "selector", "marker", "link", "hits", "cause", "epc", "status",
             "badvaddr", "context", "xcontext", "entryhi", "fcsr", "vector", "recovery",
             "kernel_status")
    samples = [dict(zip(names, struct.unpack_from(">8I2Q4I4Q4I", data, 88 + i * stride)))
               for i in range(count)]
    return {"id": test_id, "complete": bool(complete), "checks": log[0], "failures": log[1],
            "first_failure": {"arm": log[2], "field": log[3], "actual": log[4],
                              "expected": log[5]}, "elapsed_count": log[-1], "samples": samples}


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
