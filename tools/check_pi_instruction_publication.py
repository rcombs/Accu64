#!/usr/bin/env python3
"""Decode PIP1 PI DMA instruction-publication observations."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data)<112:
        raise ValueError("Truncated PIP1 header")
    h=struct.unpack_from(">8I",data)
    if h[:3]!=(0x50495031,1,2004) or h[4]!=72 or h[3]>20 or len(data)!=112+72*h[3]:
        raise ValueError("Unsupported PIP1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,32)
    names=("mode","target","source","old_marker","preset","pre","stale","post","ram_word",
           "done","flags","before","after","dram","cart","mi","ack","elapsed_count")
    samples=[dict(zip(names,struct.unpack_from(">18I",data,112+72*i))) for i in range(h[3])]
    saved=struct.unpack_from(">4I",data,96)
    return {"id":h[2],"count":h[3],"complete":bool(h[5]),"source":h[6],"source_bytes":h[7],
            "saved_dram":saved[0],"saved_cart":saved[1],"claimed":saved[2],"saved_status":saved[3],
            "checks":log[0],"failures":log[1],"elapsed_count":log[-1],
            "first_failure":dict(zip(("arm","field","actual","expected"),log[2:6])),"samples":samples}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture",type=Path);p.add_argument("--check",action="store_true")
    args=p.parse_args();d=decode(args.capture.read_bytes());print(json.dumps(d,indent=2))
    if args.check and (not d["complete"] or not d["checks"] or d["failures"]):raise SystemExit(1)


if __name__=="__main__":main()
