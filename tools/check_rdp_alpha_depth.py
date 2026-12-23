#!/usr/bin/env python3
"""Decode RAD1 RGBA16 color, hidden-coverage and depth observations."""
import argparse
import json
from pathlib import Path
import struct

FIELDS=('aa','force','memory_factor','control','memory_color','texture','alpha','count',
        'admitted','color','depth','witness','final_color','final_depth','som','stored')


def decode(data):
    if len(data)<128:
        raise ValueError('Truncated RAD1 header')
    h=struct.unpack_from('>8I',data)
    if h[:2]!=(0x52414431,1) or not 2830<=h[2]<=2837 or h[4]!=3728 or h[3]>64 or len(data)!=128+h[3]*3728:
        raise ValueError('Unsupported RAD1 packet')
    log=struct.unpack_from('>4I2Q4IQ2I',data,32)
    samples=[]
    for i in range(h[3]):
        w=struct.unpack_from('>932I',data,128+i*3728)
        s=dict(zip(FIELDS,w[:16]))
        s['io']=[dict(zip(('begin','end','start_seen','end_seen','current','status','mi','ack','elapsed','complete'),w[16+j*10:26+j*10])) for j in range(2)]
        s['commands']=[w[36+j*128:164+j*128] for j in range(2)]
        s['pixels']=[w[292+j*128:420+j*128] for j in range(2)]
        s['zbuffer']=[w[548+j*128:676+j*128] for j in range(2)]
        s['source']=[w[804+j*64:868+j*64] for j in range(2)]
        samples.append(s)
    state=dict(zip(('claimed','log','status','mask','dp','restored_status','restored_mask','restored_dp'),struct.unpack_from('>8I',data,96)))
    return dict(version=h[1],id=h[2],count=h[3],complete=bool(h[5]),checks=log[0],failures=log[1],
                first_failure=dict(zip(('arm','field','actual','expected'),log[2:6])),
                elapsed_count=log[-1],state=state,samples=samples)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture',type=Path);p.add_argument('--check',action='store_true')
    a=p.parse_args();d=decode(a.capture.read_bytes());print(json.dumps(d,indent=2))
    if a.check and (not d['complete'] or not d['checks'] or d['failures']):
        raise SystemExit(1)


if __name__=='__main__':
    main()
