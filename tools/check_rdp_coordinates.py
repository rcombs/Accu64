#!/usr/bin/env python3
"""Decode RCO1 numeric tile-coordinate/filter observations and ROM verdict."""
import argparse
import json
from pathlib import Path
import struct
if __package__:
    from .generate_rdp_coordinates import FIELDS
else:
    from generate_rdp_coordinates import FIELDS


def decode(data):
    if len(data)<128:raise ValueError("Truncated RCO1 header")
    h=struct.unpack_from(">8I",data)
    if h[:2]!=(0x52434f31,1) or h[2] not in (2610,2611,2612) or h[4]!=1464 or h[3]>177 or len(data)!=128+h[3]*1464:
        raise ValueError("Unsupported RCO1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,32)
    samples=[]
    for i in range(h[3]):
        words=struct.unpack_from(">366I",data,128+i*1464)
        s=dict(zip(FIELDS,words[:20]))
        for k in ("s","t","dsdx","dtdy"):
            if s[k]&0x80000000:s[k]-=1<<32
        s["io"]=dict(zip(("begin","end","start_seen","end_seen","current","status","mi","ack","elapsed","complete"),words[20:30]))
        s.update(expected=words[30:46],pixels=words[46:174],source=words[174:238],commands=words[238:366])
        samples.append(s)
    state=dict(zip(("claimed","log","status","mask","dp","restored_status","restored_mask","restored_dp"),
                   struct.unpack_from(">8I",data,96)))
    return {"id":h[2],"count":h[3],"complete":bool(h[5]),"width":h[6],"height":h[7],
            "checks":log[0],"failures":log[1],"elapsed_count":log[-1],"state":state,
            "first_failure":dict(zip(("arm","field","actual","expected"),log[2:6])),"samples":samples}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture",type=Path);p.add_argument("--check",action="store_true")
    args=p.parse_args();d=decode(args.capture.read_bytes());print(json.dumps(d,indent=2))
    if args.check and (not d["complete"] or not d["checks"] or d["failures"]):raise SystemExit(1)


if __name__=="__main__":main()
