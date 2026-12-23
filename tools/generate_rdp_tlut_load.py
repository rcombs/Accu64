#!/usr/bin/env python3
"""Original numeric TMEM references for one-row LoadTLUT packing probes.

The ordinary source16/tile4 case follows SGI Command Summary table10.
The other encodings are deliberate hardware probes, not supported SDK use.
Addresses below are halfwords in the four interleaved TMEM banks. Reference
facts were cross-checked against angrylion tex/tmem at 9c8b9ed3 and parallel-rdp
tmem_update at ares1875ec6; no upstream implementation or image is embedded.
"""
from pathlib import Path
import argparse


def seed(i, pattern):
    return ((i * 0x9e37 + pattern * 0x3197) ^ 0xa55a) & 65535


def source(i, pattern):
    return ((i * 29 + (i >> 3) * 17 + pattern * 53) ^ 0xb6) & 255


def reference(src, tile, base, sl, count, source_offset, pattern):
    if source_offset & 7:
        raise ValueError('Texture image pointer must be 8-byte aligned (manual13.11)')
    result = [seed(i, pattern) for i in range(2048)]
    advance = {1: 8, 2: 1, 3: 2}[src]
    step = {1: 32, 2: 16, 3: 8}[src]
    # Source bursts cover both endpoint sectors; an unaligned source S
    # may add a final burst even when count is an exact sector multiple.
    for pixel in range(0, count + sl % advance, advance):
        iteration = pixel // advance
        address = source_offset + (sl * (1 << src) // 2) + iteration * (2 if src == 2 else 8)
        lanes = [source(address + 2*i, pattern) * 256 + source(address + 2*i+1, pattern)
                 for i in range(4)]
        if not address & 1:
            lanes = lanes[:1] * 4
        s = iteration * step
        halfword = (base * 4 + (s >> max(2-tile, 0))) & 2047
        if tile == 3:
            pair = halfword & 1022
            for index, lane in ((pair, 0), (pair | 1024, 1),
                                ((pair+1) & 1023, 2), (((pair+1) & 1023) | 1024, 3)):
                result[index] = lanes[lane]
        else:
            group = halfword & 0x7fc
            result[group:group+4] = lanes
    return result


def groups():
    matrix = [(src, tile, 256, 0, 128, 0) for src in (1, 2, 3) for tile in range(4)]
    edges = [(2, 0, 448, 0, 256, 0), (2, 0, 256, 4, 128, 0),
             (1, 0, 256, 4, 128, 0), (3, 0, 256, 4, 128, 0),
             (2, 0, 256, 0, 128, 8), (1, 0, 256, 0, 128, 16),
             (3, 0, 256, 0, 128, 24), (2, 3, 448, 4, 128, 8)]
    return [(matrix, 0), (matrix, 1), (edges, 1)]


def render():
    lines = ['/* Original numeric references; tools/generate_rdp_tlut_load.py. */']
    for group, (cases, pattern) in enumerate(groups()):
        lines.append(f'static const struct rtl_vector rtl_group{group}[] = {{')
        for case in cases:
            lines.append('    {' + ','.join(map(str, (*case, pattern))) + ', {')
            words = reference(*case, pattern)
            for i in range(0, 2048, 16):
                lines.append('        ' + ','.join(f'0x{x:04x}' for x in words[i:i+16]) + ',')
            lines.append('    }},')
        lines.append('};')
    return '\n'.join(lines) + '\n'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--check', action='store_true')
    args = p.parse_args()
    path = Path('src/rdp/rdp_tlut_load_vectors.inc')
    text = render()
    if args.check:
        if path.read_text() != text:
            raise SystemExit('LoadTLUT references differ')
    else:
        path.write_text(text)


if __name__ == '__main__':
    main()
