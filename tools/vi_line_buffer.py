#!/usr/bin/env python3
"""Predict the stopped N64 VI line buffer for one progressive NTSC field.

See docs/vi-line-buffer.md for the measured domain and counterexamples.
Addresses refer to big-endian RDRAM, in bytes. A group is two 32-bit
words, the packed hidden bits and a zero, in diagnostic address order.
"""
import argparse
import json
from pathlib import Path
import struct


def cpu_group(left, right):
    """Hidden bits for the 32-bit CPU stores used in the tag experiments."""
    aux = 0
    for word in (left, right):
        for bit in (16, 0):
            aux = (aux << 2) | (3 if word & (1 << bit) else 0)
    return left, right, aux, 0


def fully_covered(group, bpp):
    left, right, aux, _ = group
    if bpp == 4:
        return left & right & 0xe0 == 0xe0
    return aux == 0xff and left & right & 0x10001 == 0x10001


def predict(registers, *, read=None, previous=None, coverage=None):
    """Return source addresses, optional diagnostic slots and model limits.

    read(byte_address) supplies a group, including its hidden byte.
    previous is a sequence of 128 diagnostic slots. Without it, retained
    values are unknown. coverage(address, bytes_per_pixel) returns whether
    the entire 8-byte group is fully covered, for mode 1 address-only use.
    """
    ctrl = registers["ctrl"]
    if (ctrl & 3) not in (2, 3) or ctrl & 0x40:
        raise ValueError("requires progressive RGBA16 or RGBA32 scanout")
    if previous is not None and len(previous) != 128:
        raise ValueError("expected 128 previous diagnostic slots")
    if read and coverage:
        raise ValueError("supply either RDRAM groups or a coverage callback")
    mode = (ctrl >> 8) & 3
    bpp = 2 if (ctrl & 3) == 2 else 4
    pitch = (registers["width"] & 0xfff) * bpp
    origin = registers["origin"] & 0xffffff

    def halves(key, mask):
        value = registers[key]
        return (value >> 16) & mask, value & mask

    h0, h1 = halves("h_video", 1023)
    v0, v1 = halves("v_video", 1023)
    u, dx = halves("x_scale", 4095)
    v, dy = halves("y_scale", 4095)
    if h1 < h0 or v1 < v0:
        raise ValueError("inverted video windows are outside the model")
    lines = (v1 // 2) - (v0 // 2)
    span = h1 - h0
    warnings = []
    if origin % 8 or pitch % 8:
        warnings.append("unaligned row bases can change bank selection and split transfers")
    if h0 < 48 or h1 > 768 or span < 32 or v0 < 32 or v1 > 511:
        warnings.append("window outside the main sweep, including possible blanking or line wrap")
    if dx < 192 or dx * bpp > (2048, 1280, 4096, 4096)[mode]:
        warnings.append("scale outside the conservative range, fetches may be incomplete")
    if pitch < 32:
        warnings.append("narrow pitch outside the sweep")
    if ((ctrl & ~0x1031f) != 0x3000 or registers.get("h_sync", 3093) != 3093
            or registers.get("v_sync", 525) != 525):
        warnings.append("nonstandard control or timing outside the sweep")

    # The first burst is in the upper half. Subsequent bursts alternate.
    # The second has a fixed threshold. Later thresholds follow X carry.
    block = (32, 32, 64, 128)[mode]
    pixels = block // bpp
    delay = pixels * (2 if dx <= 512 else 1)
    sources = [None] * 32
    row = origin
    frac = v & 1023
    for _ in range(lines):
        start = row + (u >> 10) * bpp
        phase = (start % 8 // bpp) * 1024 + (u & 1023)
        last = 0
        if h0 >= delay and span + 2 >= delay:
            last = 1 + ((span + 2 - delay) * dx + phase) // (pixels * 1024)

        # Best effort for unaligned rows. A whole-pixel displacement of
        # the row can reverse bank parity after block 1. Crossing an
        # eight-byte boundary with the initial X offset cancels the flip.
        flip = row % 8 >= bpp and start // 8 == row // 8
        for k in range(last + 1):
            bank = 0 if k & 1 else 16
            if flip and k >= 2:
                bank = 16 - bank
            base = (start & ~7) + k * block

            def put(lane, delta, first=0, end=block // 8):
                source = (base + delta * pitch) & ~7
                for i in range(first, end):
                    sources[bank + (lane + i) % 16] = source + 8 * i

            if mode >= 2:
                put(0, 0)
                if mode == 2 and frac:
                    put(8, 1)
                continue

            # Conditional AA fetches the center row(s) with an 8-byte
            # extension at either end. The extensions wrap within a bank.
            if mode == 1:
                if not read and not coverage:
                    raise ValueError("mode 1 needs RDRAM or an explicit coverage assumption")
                centers = (0, 1) if frac else (0,)
                for delta in centers:
                    put(delta * 8, delta, -1, 5)
                addresses = (sources[bank + (delta * 8 + i) % 16]
                             for delta in centers for i in range(-1, 5))
                if all(fully_covered(read(a), bpp) if read else coverage(a, bpp)
                       for a in addresses):
                    continue

            # Always AA, or a partial pixel in the conditional AA footprint.
            put(0, 0)
            put(4, -1)
            put(8, 1)
            if frac:
                put(12, 2)

        # Only two carry bits select the row advance, even for dy > 3.0.
        advance, frac = divmod((frac + dy) & 4095, 1024)
        row += advance * pitch

    if any(a is not None and not 0 <= a < 0x1000000 for a in sources):
        warnings.append("unwrapped address outside the 24-bit VI origin range")
    slots = list(previous) if previous is not None else [None] * 128
    for i, address in enumerate(sources):
        if address is not None:
            group = read(address) if read else [None] * 4
            if len(group) != 4:
                raise ValueError("expected four slots per diagnostic group")
            slots[4*i:4*i+4] = group
    return dict(warnings=warnings, lines=lines, sources=sources, slots=slots)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("ctrl", "origin", "width", "h-video", "v-video", "x-scale", "y-scale"):
        parser.add_argument("--" + key, type=lambda s: int(s, 0), required=True)
    parser.add_argument("--previous", type=Path, help="previous prediction or snapshot JSON with slots")
    parser.add_argument("--rdram", type=Path, help="big-endian RDRAM dump starting at physical zero")
    parser.add_argument("--hidden", type=Path, help="one packed hidden byte per eight RDRAM bytes")
    parser.add_argument("--cpu-written", action="store_true", help="infer hidden bits from CPU word stores")
    parser.add_argument("--coverage", choices=("full", "partial"), help="uniform mode 1 assumption without a dump")
    args = parser.parse_args()
    if bool(args.rdram) != bool(args.hidden or args.cpu_written) or (args.hidden and args.cpu_written):
        parser.error("use --rdram with exactly one of --hidden or --cpu-written")
    read = coverage = None
    try:
        previous = json.loads(args.previous.read_text())["slots"] if args.previous else None
        if args.rdram:
            data = args.rdram.read_bytes()
            hidden = args.hidden.read_bytes() if args.hidden else None
            if hidden is not None and len(hidden) * 8 != len(data):
                parser.error("hidden data size must be one eighth of RDRAM size")

            def read(address):
                if not 0 <= address <= len(data) - 8:
                    raise ValueError(f"fetch at {address:#x} outside RDRAM dump")
                left, right = struct.unpack_from(">II", data, address)
                if hidden is None:
                    return cpu_group(left, right)
                return left, right, hidden[address // 8], 0

        if args.coverage:
            def coverage(address, bpp):
                return args.coverage == "full"

        result = predict(vars(args), read=read, previous=previous, coverage=coverage)
        if not read and previous is None:
            del result["slots"]
        print(json.dumps(result, indent=2))
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
