#!/usr/bin/env python3
"""Decode MST1 MULT stress verdicts and first-failure records."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data)<112:
        raise ValueError("Truncated MST1 header")
    h=struct.unpack_from(">12I",data)
    if h[:3] != (0x4d535431,1,1681) or h[5] != 120 or h[4]>24 or len(data)!=112+120*h[4]:
        raise ValueError("Unsupported MST1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,48)
    blocks=[]
    for i in range(h[4]):
        a=struct.unpack_from(">4I4Q4I6Q2I",data,112+120*i)
        blocks.append(dict(zip(("start","kx","kind","reserved","a","b","end_a","end_b",
                               "requested","executed","checks","failures","first_a","first_b",
                               "hi","lo","expected_hi","expected_lo","first_index","done"),a)))
    return {"id":h[2],"profile":h[3],"count":h[4],"complete":bool(h[6]),"flags":h[7],
            "code":h[8],"status":h[9],"elapsed_count":h[10],"checks":log[0],"failures":log[1],
            "first_failure":dict(zip(("arm","field","actual","expected"),log[2:6])),"blocks":blocks}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture",type=Path);p.add_argument("--check",action="store_true")
    args=p.parse_args();d=decode(args.capture.read_bytes());print(json.dumps(d,indent=2))
    if args.check and (not d['complete'] or d['flags'] or d['failures'] or not d['checks']):
        raise SystemExit(1)


if __name__ == "__main__":main()
