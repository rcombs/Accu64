#!/usr/bin/env python3
"""Exact VR4300 1.0 multiply-pair expectations from PureMetal F-CPU-50/55.

The retained-multiplier and dependency rules are described in The N64's
multiplication bug, PureMetal Labs, 2026-12-24, version 1.2, sections 3/3.2.
Expectations are calculated
on the host with integers; the ROM only compares recorded register bits.
Normal floating-point products use the independent rational COP1 oracle.
"""

import argparse
from dataclasses import dataclass
from pathlib import Path

if __package__:
    from .generate_cop1_corpus import evaluate
else:
    from generate_cop1_corpus import evaluate

TARGET = Path(__file__).resolve().parents[1] / "src/cop1/cop1_multiply_vectors.inc"
OPS = ("MUL.S", "MUL.D", "MULT", "MULTU", "DMULT", "DMULTU")
UP = (7, 14, 10, 10, 14, 14)
WIDTH = (32, 64, 32, 32, 64, 64)
MASK64 = (1 << 64) - 1
DEPENDENCIES = ("read-fs", "read-ft", "independent", "write-only-alias")
V2_VECTORS = 284


def signed(value, bits):
    value &= (1 << bits) - 1
    return value - (1 << bits) if value >> (bits - 1) else value


def fraction_bits(fmt):
    return 52 if fmt else 23


def significand(fmt, value):
    bits = fraction_bits(fmt)
    return (value & ((1 << bits) - 1)) | (1 << bits)


def exponent(fmt, value):
    return (value >> fraction_bits(fmt)) & (2047 if fmt else 255)


def nan(fmt, value):
    return exponent(fmt, value) == (2047 if fmt else 255) and bool(value & ((1 << fraction_bits(fmt)) - 1))


def trigger(fmt, a, b):
    return any((v & ((1 << WIDTH[fmt] - 1) - 1)) == 0 or
               exponent(fmt, v) == (2047 if fmt else 255) for v in (a, b))


def digit(register, index):
    """Radix-eight Booth digit, including the carry from the bit below it."""
    bit = 3 * index
    return signed(register >> bit, 3) + ((register << 1 >> bit) & 1)


def leftover(fmt, a, b, multiplicand, before=None):
    """Retained OLD plus STEP, scaled by 2**24 (paper rules 1-3)."""
    register = significand(fmt, b) << UP[fmt]
    old_m = 8 * significand(fmt, a)

    def term(d, current):
        return d * (old_m if abs(d) == 3 else current)

    old = sum(term(digit(register, i), old_m) << (3 * i) for i in range(4)) if before is None else before
    for i in range(4, 8):
        old += term(digit(register, i), old_m if i < 7 else multiplicand) << (3 * i)
    if nan(fmt, a) or nan(fmt, b):
        digits = [digit(register, i) for i in range(8, 12)]
    else:
        register = 4 * (significand(fmt, a) | significand(fmt, b))
        digits = [digit(register, i) for i in range(4)]
    step = sum(term(digits[i], multiplicand) << (3 * i) for i in range(3))
    step += digits[3] * multiplicand << 9  # e3 has the new triple.
    return old + (step << 24)


def kept(value, op):
    """Discard the signed first multiplier step, without a width wrap."""
    return value - (signed(value << UP[op], 12) >> UP[op])


def ordinary_fp(fmt, a, b):
    f, width = fraction_bits(fmt), WIDTH[fmt]
    inf = (2047 if fmt else 255) << f
    magnitude = (1 << (width - 1)) - 1
    aa, bb = a & magnitude, b & magnitude
    sign = (a ^ b) & (1 << (width - 1))
    if nan(fmt, a) or nan(fmt, b) or {aa, bb} == {0, inf}:
        return 0x7ff7ffffffffffff if fmt else 0x7fbfffff
    if aa == inf or bb == inf:
        return sign | inf
    return evaluate(a, b, 2, width, 0)[0]


def floating(fmt, a, b, op, x, y, before=None):
    """Affected floating result, restricted to the paper's round-nearest domain."""
    f = fraction_bits(op)
    # Empty fractions bypass the bad partial product, even for 0 and infinity.
    if not (x & ((1 << f) - 1)) or not (y & ((1 << f) - 1)):
        return ordinary_fp(op, x, y)
    z = 27 + UP[op]
    product = (significand(op, x) * kept(significand(op, y), op) << z)
    product += leftover(fmt, a, b, 8 * significand(op, x), before)
    top = (product >> (2 * f + 1 + z)) & 1
    product %= 1 << (2 * f + 2 + z)
    shift = f + top + z
    mantissa, tail = divmod(product, 1 << shift)
    # When the top two significand-product bits are zero, hardware truncates.
    if product >> (shift + f):
        half = 1 << (shift - 1)
        mantissa += tail > half or tail == half and bool(mantissa & 1)
    exp = exponent(op, x) + exponent(op, y) - (1023 if op else 127)
    exp += top or (mantissa >> (f + 1))
    return (((x ^ y) & (1 << (WIDTH[op] - 1))) |
            ((exp & (2047 if op else 255)) << f) | (mantissa & ((1 << f) - 1)))


def integer(fmt, a, b, op, x, y, before=None):
    bits = WIDTH[op]
    xx = signed(x, bits) if op in (2, 4) else x & ((1 << bits) - 1)
    yy = signed(y, bits) if op in (2, 4) else y & ((1 << bits) - 1)
    value = xx * kept(yy, op) + (leftover(fmt, a, b, xx, before) >> (24 + UP[op]))
    return value % (1 << (2 * bits))


def halves(value, op):
    bits = WIDTH[op]
    lo, hi = value & ((1 << bits) - 1), value >> bits
    if bits == 32:
        lo, hi = signed(lo, 32) & MASK64, signed(hi, 32) & MASK64
    return lo, hi


@dataclass(frozen=True)
class Vector:
    fmt: int
    a: int
    b: int
    op: int
    x: int
    y: int
    repeat: int = 1
    dependency: int = 0

    def normal(self):
        if self.op < 2:
            return ordinary_fp(self.op, self.x, self.y), 0
        bits = WIDTH[self.op]
        x, y = (signed(v, bits) if self.op in (2, 4) else v & ((1 << bits) - 1)
                for v in (self.x, self.y))
        return halves(x * y % (1 << (2 * bits)), self.op)

    def early(self):
        a, b = self.a, self.b
        before = None
        if self.repeat == 2:
            # A read-after-write dependency waits for the first result and
            # clears its retained state, even if that result equals its input.
            if self.dependency == 0:
                a = ordinary_fp(self.fmt, a, b)
            elif self.dependency == 1:
                b = ordinary_fp(self.fmt, a, b)
            elif trigger(self.fmt, a, b):
                before = leftover(self.fmt, a, b, 8 * significand(self.fmt, a)) >> 24
        if not trigger(self.fmt, a, b):
            return self.normal()
        if self.op < 2:
            return floating(self.fmt, a, b, self.op, self.x, self.y, before), 0
        return halves(integer(self.fmt, a, b, self.op, self.x, self.y, before), self.op)


def vectors():
    # Preserve all 96 old combinations; the ROM crosses each with three layouts.
    for fmt in (0, 1):
        one_half = 0x3ff8000000000000 if fmt else 0x3fc00000
        sources = [one_half, 0, 0x7ff0000000000000 if fmt else 0x7f800000,
                   0x7ff8000000000000 if fmt else 0x7fc00000]
        for source in sources:
            for swap in (False, True):
                a, b = (one_half, source) if swap else (source, one_half)
                for op in range(6):
                    x, y = ((0x3fc00000, 0xc0200000) if op == 0 else
                            (0x3ff8000000000000, 0xc004000000000000) if op == 1 else (0x12345678, 55))
                    yield Vector(fmt, a, b, op, x, y)

    for fmt in (0, 1):
        f, bias = fraction_bits(fmt), 1023 if fmt else 127
        one, inf, snan = bias << f, (2 * bias + 1) << f, ((2 * bias + 1) << f) | (1 << (f - 1))
        fraction = 0x123456789abcd if fmt else 0x12345
        other = one | fraction
        sources = [(0, one), (inf, one), (0, 0), (inf, inf), (0, other),
                   (other, 0), (inf, other), (other, inf), (snan | fraction, other),
                   (other, snan | fraction), (0, (bias + 6) << f | (fraction ^ 0x1dc6))]
        for index, (a, b) in enumerate(sources):
            for op in range(6):
                if op == 0:
                    x, y = 0x3f812345, 0x3f800320 | (index % 4 * 8 + 1)
                elif op == 1:
                    x, y = 0x3ff123456789abcd, 0x3ffedcba98765432 + index
                else:
                    x, y = ((0x12345, 0x320 + index % 4) if op < 4 else
                            (0x123456789abcdef, 0xfedcba9876543210 + index))
                    if op == 2 and index & 1:
                        x = -x & MASK64
                yield Vector(fmt, a, b, op, x, y)
        # The second producer reads fs written by the first: only it counts.
        for a in (0, inf):
            for op in range(6):
                x, y = ((0x3f812345, 0x3f800321) if op == 0 else
                        (0x3ff123456789abcd, 0x3ffedcba98765432) if op == 1 else
                        (0x12345, 0x323))
                yield Vector(fmt, a, other, op, x, y, 2)
        # An empty second significand fraction must bypass the corruption.
        for op in (0, 1):
            for special in (0, (127 if not op else 1023) << fraction_bits(op),
                            (128 if not op else 1024) << fraction_bits(op),
                            (255 if not op else 2047) << fraction_bits(op)):
                yield Vector(fmt, snan | fraction, other, op,
                             0x3f812345 if not op else 0x3ff123456789abcd, special)
    # Published bit-exact examples, including the Revision-Test trigger.
    yield Vector(0, 0, 0x3f800000, 2, 0x12345, 0x321)
    yield Vector(0, 0, 0x3f800000, 0, 0x3f812345, 0x3f800321)
    yield Vector(0, 0, 0xc2a0fdc6, 3, 0x011c0dbd, 0x9e66fae6)
    yield Vector(0, 0x7f800000, 0x37bad25f, 0, 0x38978b5d, 0x0c50a394)
    # MUL.D usually rounds away the error. These normal operands expose both
    # directions of its one-ULP error, following each producer precision.
    double_rounding = (
        (0, 0, 0x3f9f0341, 0x3ff2a8d784c4cd07, 0x3ff7ee4249e4e55d),
        (0, 0, 0x3fe77732, 0x3ffe355d5a43355c, 0x3ffbb80bdefd6436),
        (0, 0x7f800000, 0x3f813f62, 0x3ff1c983279aa59c, 0x3ff909b47c6177d7),
        (0, 0x7f800000, 0x3ff2baab, 0x3ff75b87f954951e, 0x3ffa89a54648bbb4),
        (0, 0x7fc12345, 0x3ffdb824, 0x3ff6cf22f18aca54, 0x3ff64b121a11cac0),
        (0, 0x7fc12345, 0x3fcb3664, 0x3ff957df504bb908, 0x3ffaaee553d06c7a),
        (1, 0, 0x3ff61fc2ce16ee10, 0x3ff21d6a9c6b47cc, 0x3ff3a68dfffde243),
        (1, 0, 0x3ffd49483e750783, 0x3ffdc16b49206d4c, 0x3ff93d1e272cfe96),
        (1, 0x7ff0000000000000, 0x3ff737b6f723d6cb, 0x3ffc1b42afad43a6, 0x3ff29586089430a1),
        (1, 0x7ff0000000000000, 0x3ff5f2b44abc0302, 0x3ff4e787fa41fb84, 0x3ff80588685d1973),
        (1, 0x7ff8000000012345, 0x3ff9c6dd0c36fe65, 0x3ff9cb2e31efaad9, 0x3ff0937224a5e3cc),
        (1, 0x7ff8000000012345, 0x3ff2a311c36807b1, 0x3ff5ae780de51bfe, 0x3ffff514fb55ee49),
    )
    for fmt, a, b, x, y in double_rounding:
        yield Vector(fmt, a, b, 1, x, y)
    # Append the other dependency arrangements, preserving every old arm index.
    for fmt in (0, 1):
        f, bias = fraction_bits(fmt), 1023 if fmt else 127
        inf = (2 * bias + 1) << f
        other = (bias << f) | (0x123456789abcd if fmt else 0x12345)
        for a in (0, inf):
            for op in range(6):
                x, y = ((0x3f812345, 0x3f800321) if op == 0 else
                        (0x3ff123456789abcd, 0x3ffedcba98765432) if op == 1 else
                        (0x12345, 0x323))
                for dependency in (1, 2, 3):
                    yield Vector(fmt, a, other, op, x, y, 2, dependency)


def render():
    cases = list(vectors())
    lines = ["/* Generated by tools/generate_cop1_multiply_vectors.py.",
             " * PureMetal Labs, The N64's multiplication bug v1.2 (2026-12-24), F-CPU-50/55. */",
             f"#define MUL_VECTORS {len(cases)}", "static const struct multiply_vector multiply_vectors[] = {"]
    for v in cases:
        # Word signed inputs are canonical GPR values; malformed operands have a separate test.
        x, y = (signed(n, 32) & MASK64 for n in (v.x, v.y)) if v.op == 2 else (v.x, v.y)
        values = (v.a, v.b, ordinary_fp(v.fmt, v.a, v.b), x, y, *v.normal(), *v.early())
        words = ", ".join(f"UINT64_C(0x{n:016x})" for n in values)
        lines.append(f"    {{{words}, {v.fmt}, {v.op}, {v.repeat}, {v.dependency}}},")
    return "\n".join(lines + ["};", ""])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    text = render()
    if args.check:
        if TARGET.read_text() != text:
            p.exit(1, "multiply-pair vectors differ from the exact oracle\n")
    else:
        TARGET.write_text(text)


if __name__ == "__main__":
    main()
