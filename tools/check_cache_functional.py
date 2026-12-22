#!/usr/bin/env python3
"""Decode CFO1 functional CACHE observations and the ROM's exact verdict."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) < 88:
        raise ValueError("CFO1 header is truncated")
    magic, version, test_id, count, stride, complete = struct.unpack_from(">6I", data)
    if magic != 0x43464f31 or (version, stride) not in ((1, 112), (2, 176)) or count > 304:
        raise ValueError("Unsupported CFO1 header")
    if len(data) != 88 + count * stride:
        raise ValueError("CFO1 sample length does not match its header")
    log = struct.unpack_from(">4I2Q4IQ2I", data, 24)
    samples = []
    for i in range(count):
        a = struct.unpack_from(">28I", data, 88 + i * stride)
        s = dict(zip(("state", "offset", "op", "normal", "hits", "cause", "tag_before",
                      "tag_after"), a))
        s.update(observed=a[8:24], marker=a[24])
        if version >= 2:
            frame = struct.unpack_from(">4I4Q4I", data, 88 + i * stride + 112)
            s["trap"] = dict(zip(("hits", "cause", "epc", "status", "badvaddr", "context",
                                   "xcontext", "entryhi", "fcsr", "vector", "recovery",
                                   "kernel_status"), frame))
        samples.append(s)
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
