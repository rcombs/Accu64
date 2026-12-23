#!/usr/bin/env python3
"""Original palette-bank and size-reinterpretation numeric references."""
import argparse
from pathlib import Path


def palette(i, pattern):
    return ((i*0x3197+pattern*0x137) ^ 0xa55a) & 65535


def decode(word, kind):
    if kind == 2:
        return (word >> 8,)*3 + (word & 255,)
    return tuple(((word >> shift) & 31)*8+((word >> shift) & 31)//4
                 for shift in (11, 6, 1)) + ((word & 1)*255,)


def index(size, x, y, pattern):
    j=y*16+x
    return ((j*7+pattern*11) & (15 if size == 0 else 63))


def vector(size, bank, kind, pattern, method, sampling):
    stride = (8, 16, 32, 32)[size]
    source = bytearray([0xc3]*64)
    for y in range(2):
        for x in range(16):
            value=index(size, x, y, pattern)
            at=y*stride+(x//2 if size == 0 else x if size == 1 else x*2)
            if size == 0:
                source[at]=(source[at] & (15 if x%2 == 0 else 240)) | (value << (0 if x%2 else 4))
            elif size == 1:
                source[at]=value
            else:
                source[at]=value
                source[at+1]=(x*73+y*53+pattern*29) & 255
    expected=[]
    for x in range(8):
        colors=[]
        for lane, (dx, dy) in enumerate(((0, 0), (1, 0), (0, 1), (1, 1))):
            # SAMPLE_TYPE=0 still reads all four palette lanes of one index.
            i=index(size, x+(dx if sampling == 1 else 0), dy if sampling == 1 else 0, pattern)
            if size == 0:
                i |= bank*16
            entry=i*4+lane if method else i
            colors.append(decode(palette(entry, pattern), kind))
        rgba=colors[0] if sampling == 0 else tuple(colors[0][c]+
            ((8*(colors[1][c]-colors[0][c])+8*(colors[2][c]-colors[0][c])+16) >> 5)
            for c in range(4))
        expected.append(sum(v << shift for v, shift in zip(rgba, (24, 16, 8, 0))))
    return (size, kind, bank, pattern, method, sampling, 16, stride, stride//8), source, expected


def render():
    lines=['/* Original numeric references; tools/generate_rdp_palette_reinterpretation.py. */',
           'static const uint16_t rpr_palette[2][256] = {']
    for pattern in range(2):
        lines.append('    {')
        for i in range(0, 256, 16):
            lines.append('        '+','.join(f'0x{palette(j, pattern):04x}' for j in range(i, i+16))+',')
        lines.append('    },')
    lines.append('};')
    for sampling in range(3):
        lines.append(f'static const struct rpr_vector rpr_group{sampling}[] = {{')
        for size, bank in ((0, 0), (0, 1), (1, 0), (2, 0), (3, 0)):
            for kind in (1, 2):
                for pattern in range(2):
                    for method in range(2):
                        fields, source, expected=vector(size, bank, kind, pattern, method, sampling)
                        lines.append('    {'+','.join(map(str, fields))+', {'+
                                     ','.join(f'0x{x:02x}' for x in source)+'}, {'+
                                     ','.join(f'0x{x:08x}' for x in expected)+'}},')
        lines.append('};')
    return '\n'.join(lines)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--check', action='store_true')
    args=p.parse_args()
    path=Path('src/rdp/rdp_palette_reinterpretation_vectors.inc')
    text=render()
    if args.check:
        if path.read_text() != text:
            raise SystemExit('Palette references differ')
    else:
        path.write_text(text)


if __name__ == '__main__':
    main()
