#!/usr/bin/env python3
"""Decode RCI1 numeric programmable combiner/key input observations and ROM verdict."""
import argparse
import json
from pathlib import Path
import struct
if __package__:
    from .generate_rdp_combiner_inputs import FIELDS
else:
    from generate_rdp_combiner_inputs import FIELDS


def decode(data):
    if len(data)<128:raise ValueError("Truncated RCI1 header")
    h=struct.unpack_from(">8I",data)
    if (h[0]!=0x52434931 or h[1] not in (1,2)) or not 2640<=h[2]<=2649 or h[4]!=872 or h[3]>256 or len(data)!=128+h[3]*872:
        raise ValueError("Unsupported RCI1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,32)
    samples=[]
    for i in range(h[3]):
        words=struct.unpack_from(">218I",data,128+i*872)
        s=dict(zip(FIELDS,words[:16]))
        if h[1]==1:s["draw_mask"]=3 if s["draw_mask"] else 0
        s["io"]=dict(zip(("begin","end","start_seen","end_seen","current","status","mi","ack","elapsed","complete"),words[16:26]))
        s.update(pixels=words[26:154],commands=words[154:218])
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
