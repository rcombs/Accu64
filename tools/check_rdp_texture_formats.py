#!/usr/bin/env python3
"""Decode RTF1 numeric texture format, alpha and palette observations."""
import argparse
import json
from pathlib import Path
import struct
if __package__:
    from .generate_rdp_texture_formats import FORMATS
else:
    from generate_rdp_texture_formats import FORMATS


def decode(data):
    if len(data)<128:raise ValueError("Truncated RTF1 header")
    h=struct.unpack_from(">8I",data)
    if h[:3]!=(0x52544631,1,2600) or h[4]!=2056 or h[3]>54 or len(data)!=128+h[3]*2056:
        raise ValueError("Unsupported RTF1 packet")
    log=struct.unpack_from(">4I2Q4IQ2I",data,32)
    samples=[]
    for i in range(h[3]):
        words=struct.unpack_from(">514I",data,128+i*2056)
        s=dict(zip(("family","pattern","alpha","format","size","lut","bank","source_stride"),words[:8]))
        if s["family"]>=len(FORMATS):raise ValueError("Unknown RTF1 family")
        s["name"]=FORMATS[s["family"]][0]
        s["io"]=dict(zip(("begin","end","start_seen","end_seen","current","status","mi","ack","elapsed","complete"),words[8:18]))
        s.update(expected=words[18:34],pixels=words[34:162],source=words[162:226],
                 palette=words[226:386],commands=words[386:514])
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
