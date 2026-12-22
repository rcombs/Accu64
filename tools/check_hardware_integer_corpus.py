#!/usr/bin/env python3
"""Decode HGC1 independently imported hardware-reference observations."""
import argparse
import json
from pathlib import Path
import struct

if __package__:
    from .import_hardware_integer_corpus import FAMILIES
else:
    from import_hardware_integer_corpus import FAMILIES


def decode(data):
    if len(data) < 96:
        raise ValueError("Truncated HGC1 header")
    magic, version, test_id, count, stride, complete, code, memory = struct.unpack_from(">8I",data)
    if magic != 0x48474331 or version != 1 or stride != 208 or count > 1152:
        raise ValueError("Unsupported HGC1 packet")
    if len(data) != 96 + count*stride:
        raise ValueError("HGC1 packet length does not match its header")
    log = struct.unpack_from(">4I2Q4IQ2I",data,32)
    samples = []
    for i in range(count):
        a = struct.unpack_from(">8I10Q8I4I4Q4I",data,96+i*stride)
        s = dict(zip(("family","source_index","operand","form","delay","instruction",
                      "mode","normal","a","b","expected","extra"),a))
        if s["family"] >= len(FAMILIES):
            raise ValueError("Unknown hardware family")
        s.update(name=FAMILIES[s["family"]][0],gpr=a[12:16],hi=a[16],lo=a[17],memory=a[18:26])
        s["trap"] = dict(zip(("hits","cause","epc","status","badvaddr","context",
                              "xcontext","entryhi","fcsr","vector","recovery","kernel_status"),a[26:]))
        samples.append(s)
    return {"id":test_id,"count":count,"complete":bool(complete),"code":code,"memory":memory,
            "checks":log[0],"failures":log[1],"first_failure":{"arm":log[2],"field":log[3],
                                                               "actual":log[4],"expected":log[5]},
            "elapsed_count":log[-1],"samples":samples}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture",type=Path)
    parser.add_argument("--check",action="store_true")
    args = parser.parse_args()
    result = decode(args.capture.read_bytes())
    print(json.dumps(result,indent=2))
    if args.check and (not result["complete"] or not result["checks"] or result["failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
