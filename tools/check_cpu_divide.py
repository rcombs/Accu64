#!/usr/bin/env python3
"""Compare a DVS1 divider capture with the VR4300 carry recurrence."""

import argparse
from pathlib import Path
import struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4s5I")
LOG_BYTES = 64
SAMPLE = struct.Struct(">QQqq")
MASK = (1 << 67) - 1
WORD_SIGN = 1 << 31


def signed(word, bits):
    sign = 1 << (bits - 1)
    word &= 2 * sign - 1
    return (word ^ sign) - sign


def predict(rs, rt):
    numerator = abs(signed(rs, 32))
    divisor = signed(-rt if rt & WORD_SIGN else rt, 64) & MASK
    partial = quotient = 0
    subtract = 1
    for bit in range(31, -1, -1):
        shifted = ((partial << 1) | ((numerator >> bit) & 1)) & MASK
        total = shifted + (MASK - divisor + 1 if subtract else divisor)
        subtract, partial = total >> 67, total & MASK
        quotient = (quotient << 1) | subtract
    lo = signed(-quotient if (rs ^ rt) & WORD_SIGN else quotient, 32)
    return lo, signed(rs - lo * rt, 32)


def decode(data):
    if data.startswith(b"ASMB"):
        _, data = decode_mailbox(data)
    start = HEADER.size + LOG_BYTES
    if len(data) < start:
        raise ValueError("Incomplete DVS1 capture")
    magic, version, prid, status, count, profile = HEADER.unpack_from(data)
    if (magic, version) != (b"DVS1", 1) or not count or len(data) != start + count * SAMPLE.size:
        raise ValueError("Invalid DVS1 header or sample count")
    rows = list(SAMPLE.iter_unpack(data[start:]))
    if profile == 2:
        half = len(rows) // 2
        if len(rows) % 2 or any(a[:2] != b[:2] for a, b in zip(rows[:half], rows[half:])):
            raise ValueError("DVS1 KX halves have different operands")
    return prid, status, profile, rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", nargs="+", type=Path, help="DVS1 raw packet or cold-scope mailbox")
    args = parser.parse_args()
    failed = False
    for path in args.capture:
        try:
            prid, status, profile, rows = decode(path.read_bytes())
        except (OSError, ValueError) as error:
            parser.exit(1, f"{path}: {error}\n")
        mismatches = 0
        for i, (rs, rt, lo, hi) in enumerate(rows):
            want_lo, want_hi = predict(rs, rt)
            if (lo, hi) != (want_lo, want_hi):
                if mismatches < 8:
                    print(f"  Sample {i} rs={rs:016x} rt={rt:016x} LO={lo} HI={hi} "
                          f"expected LO={want_lo} HI={want_hi}")
                mismatches += 1
        print(f"{path} PRId={prid:08x} Status={status:08x} profile={profile} "
              f"{len(rows) - mismatches} of {len(rows)} DIV results match")
        failed |= bool(mismatches)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
