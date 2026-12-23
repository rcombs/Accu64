#!/usr/bin/env python3
"""Decode RPR1 palette layout, alpha and filtering observations."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data)<128:raise ValueError("Truncated RPR1 header")
    h=struct.unpack_from(">8I",data)
    if h[:2]!=(0x52505231,1) or h[2] not in (2810,2811,2812) or h[4]!=2024 or h[3]>80 or len(data)!=128+h[3]*2024:
        raise ValueError("Unsupported RPR1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,32)
    samples=[]
    for i in range(h[3]):
        words=struct.unpack_from(">506I",data,128+i*2024)
        s=dict(zip(("method","pattern","alpha","sampling","size","lut","bank","source_stride"),words[:8]))
        s["io"]=dict(zip(("begin","end","start_seen","end_seen","current","status","mi","ack","elapsed","complete"),words[8:18]))
        s.update(expected=words[18:26],pixels=words[26:154],source=words[154:218],
                 palette=words[218:378],commands=words[378:506])
        samples.append(s)
    state=dict(zip(("claimed","log","status","mask","dp","restored_status","restored_mask","restored_dp"),
                   struct.unpack_from(">8I",data,96)))
    return {"version":h[1],"id":h[2],"count":h[3],"complete":bool(h[5]),"width":h[6],"height":h[7],
            "checks":log[0],"failures":log[1],"elapsed_count":log[-1],"state":state,
            "first_failure":dict(zip(("arm","field","actual","expected"),log[2:6])),"samples":samples}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture",type=Path);p.add_argument("--check",action="store_true")
    args=p.parse_args();d=decode(args.capture.read_bytes());print(json.dumps(d,indent=2))
    if args.check and (not d["complete"] or not d["checks"] or d["failures"]):raise SystemExit(1)


if __name__=="__main__":main()
