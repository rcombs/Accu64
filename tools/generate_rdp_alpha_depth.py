#!/usr/bin/env python3
"""Original exact RGBA16 alpha/coverage/depth interaction references."""
import argparse
from pathlib import Path


def mux(cycle, p, a, m, b):
    return p << (30-2*cycle) | a << (26-2*cycle) | m << (22-2*cycle) | b << (18-2*cycle)


def rgba16(rgb, coverage):
    return (rgb[0] >> 3) << 11 | (rgb[1] >> 3) << 6 | (rgb[2] >> 3) << 1 | (coverage >> 2)


def vector(aa, force, memory_factor, control, memory_color, texture):
    times, select, on_coverage = (bool(control & (1 << bit)) for bit in range(3))
    texture_alpha = (0, 128, 255)[texture]
    product = (256 if texture_alpha == 255 else texture_alpha)
    count = product // 32 if times else 8
    alpha = min(255, product if times else 256) if select else texture_alpha
    admitted = bool(count) if aa else True
    som = 4 | 16 | 32 | 64 | (8 if aa else 0) | (16384 if force else 0) | \
        (4096 if times else 0) | (8192 if select else 0) | (128 if on_coverage else 0)
    som |= mux(0, 0, 0, memory_color, memory_factor) | mux(1, 0, 0, memory_color, memory_factor)
    stored = 7
    color, depth = 0x003f, 0xfffc
    if admitted:
        stored = 7 if force else (count-1) & 7
        pixel = (255, 0, 0)
        memory = (0, 0, 248)
        second = memory if memory_color else pixel
        if on_coverage and not count:
            rgb = second
        elif not force or (not memory_factor and alpha == 255):
            # Initial memory coverage7 and an in-front fragment prevent
            # automatic blending; no arbitrary hardware divider is needed.
            rgb = pixel
        else:
            a = alpha >> 3
            b = (255-alpha) >> 3
            if memory_factor:
                a &= 0x3c
                b = 31  # Equal DZ encodings, memory coverage7.
            rgb = tuple(((p*a+m*(b+1)) // 32) & 255 for p, m in zip(pixel, second))
        color, depth = rgba16(rgb, stored), 0x0200
    intensity = (255*(stored+1)) // 8
    witness = rgba16((intensity,)*3, 7)
    final_color, final_depth = (color, depth) if admitted else (0x07c1, 0x0400)
    return (aa, force, memory_factor, control, memory_color, texture, alpha, count,
            int(admitted), color, depth, witness, final_color, final_depth, som, stored)


def groups():
    return [[vector(aa, force, factor, control, memory, texture)
             for control in range(8) for memory in range(2) for texture in range(3)]
            for aa in range(2) for force in range(2) for factor in range(2)]


def render():
    lines=['/* Original numeric references; tools/generate_rdp_alpha_depth.py. */']
    for i, cases in enumerate(groups()):
        lines.append(f'static const struct rad_vector rad_group{i}[] = {{')
        for case in cases:
            lines.append('    {'+','.join(f'0x{x:08x}' for x in case)+'},')
        lines.append('};')
    return '\n'.join(lines)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--check', action='store_true')
    a=p.parse_args();path=Path('src/rdp/rdp_alpha_depth_vectors.inc');text=render()
    if a.check:
        if path.read_text() != text:
            raise SystemExit('Alpha/depth references differ')
    else:
        path.write_text(text)


if __name__ == '__main__':
    main()
