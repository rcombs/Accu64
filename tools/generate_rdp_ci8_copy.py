#!/usr/bin/env python3
"""Original byte-footprint references for CI8 framebuffer COPY with TLUT."""
import argparse
from pathlib import Path


def guard(i, site):
    return (0x6b7c8d5a ^ (i*0x01010100) ^ (site*0x13572468)) & 0xffffffff


def palette(i, pattern):
    levels=(0, 1, 126, 127, 128, 129, 254, 255)
    return levels[(i+pattern*3) & 7]*256+levels[(i*3+pattern+1) & 7]


def source(i, pattern):
    indices=(0, 1, 2, 7, 15, 16, 31, 63, 64, 127, 128, 191, 223, 253, 254, 255)
    return indices[((i%32)*5+(i//32)*3+pattern*7) & 15]


def footprint(x, width, compare, threshold, lookup, pattern):
    # Original-console CI8 COPY takes the high byte of one palette entry
    # per source index. Do not reuse the COPY16 four-halfword packing path.
    data=bytearray().join(guard(i, 0).to_bytes(4, 'big') for i in range(128))
    for y in range(2):
        for pixel in range(width):
            word=palette(source(y*32+pixel, pattern), pattern)
            value=word >> 8
            if not compare or value >= threshold:
                data[64+(y+1)*32+x+pixel]=value

    return [int.from_bytes(data[i:i+4], 'big') for i in range(0, 512, 4)]


def groups():
    geometry=[(x, width, 0, 0, 0, p) for x in range(8) for width in (7, 8, 9) for p in range(2)]
    tails=[(x, width, 0, 0, 0, p) for x in range(8) for width in (1, 15, 16, 17) for p in range(2)]
    alpha=[[(x, 9, 1, a, lookup, p) for x in (0, 1, 3, 7) for a in thresholds
            for lookup in range(2) for p in range(2)] for thresholds in ((0, 1, 127), (128, 254, 255))]
    return [geometry, tails]+alpha


def render():
    out=['/* Original numeric references; tools/generate_rdp_ci8_copy.py. */']
    for name, count, function, ctype in (('palette', 256, palette, 'uint16_t'), ('source', 64, source, 'uint8_t')):
        out.append(f'static const {ctype} rci_{name}[2][{count}] = {{')
        for p in range(2):
            out.append('    {'+','.join(hex(function(i, p)) for i in range(count))+'},')
        out.append('};')
    for i, cases in enumerate(groups()):
        out.append(f'static const struct rci_vector rci_group{i}[] = {{')
        for case in cases:
            out.append('    {'+','.join(map(str, case))+', {'+
                       ','.join(f'0x{x:08x}' for x in footprint(*case))+'}},')
        out.append('};')
    return '\n'.join(out)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--check', action='store_true')
    a=p.parse_args();path=Path('src/rdp/rdp_ci8_copy_vectors.inc');text=render()
    if a.check:
        if path.read_text() != text:
            raise SystemExit('CI8 COPY references differ')
    else:
        path.write_text(text)


if __name__ == '__main__':
    main()
