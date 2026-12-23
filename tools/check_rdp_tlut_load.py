#!/usr/bin/env python3
"""Decode complete RTL1 TMEM footprints, command lists and ROM verdicts."""
import argparse
import json
from pathlib import Path
import struct
if __package__:
    from .generate_rdp_tlut_load import reference
else:
    from generate_rdp_tlut_load import reference


def decode(data):
    if len(data) < 128:
        raise ValueError('Truncated RTL1 header')
    h = struct.unpack_from('>8I', data)
    if h[:2] != (0x52544c31, 1) or h[2] not in (2800, 2801, 2802) or h[4] != 13288 or h[3] > 12 or len(data) != 128+h[3]*h[4]:
        raise ValueError('Unsupported RTL1 packet')
    log = struct.unpack_from('>4I2Q4IQ2I', data, 32)
    samples = []
    for i in range(h[3]):
        w = struct.unpack_from('>3322I', data, 128+i*h[4])
        s = dict(zip(('source_size', 'tile_size', 'base', 'sl', 'count', 'source_offset', 'pattern', 'words'), w[:8]))
        s['io'] = [dict(zip(('begin', 'end', 'start_seen', 'end_seen', 'current', 'status', 'mi', 'ack', 'elapsed', 'complete'), w[8+j*10:18+j*10])) for j in range(5)]
        s['commands'] = [w[58+j*128:186+j*128] for j in range(5)]
        s.update(frame=w[698:1754], seed=w[1754:2810], input=w[2810:3322])
        expected = reference(*(s[key] for key in ('source_size', 'tile_size', 'base', 'sl', 'count', 'source_offset', 'pattern')))
        actual = [half for word in s['frame'][16:1040] for half in (word >> 16, word & 65535)]
        s['tmem_mismatches'] = [dict(byte_address=j*2, actual=a, expected=e)
                                for j, (a, e) in enumerate(zip(actual, expected)) if a != e]
        samples.append(s)
    state = dict(zip(('claimed', 'log', 'status', 'mask', 'dp', 'restored_status', 'restored_mask', 'restored_dp'), struct.unpack_from('>8I', data, 96)))
    return dict(version=h[1], id=h[2], count=h[3], complete=bool(h[5]), checks=log[0], failures=log[1],
                first_failure=dict(zip(('arm', 'field', 'actual', 'expected'), log[2:6])),
                elapsed_count=log[-1], state=state, samples=samples)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture', type=Path)
    p.add_argument('--check', action='store_true')
    a = p.parse_args()
    d = decode(a.capture.read_bytes())
    print(json.dumps(d, indent=2))
    if a.check and (not d['complete'] or not d['checks'] or d['failures']):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
