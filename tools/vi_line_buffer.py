#!/usr/bin/env python3
"""Predict the stopped N64 VI line buffer for one progressive NTSC field.

See docs/vi-line-buffer.md for the measured domain and counterexamples.
Addresses refer to big-endian RDRAM, in bytes. A group is two 32-bit
words, the packed hidden bits and a zero, in diagnostic address order.
"""
import argparse
import json
import math
from pathlib import Path
import struct


NTSC_COUNT_PER_LINE = 3094 * 46_875_000 / 48_681_818


def opportunities(h0, span, pixels, bpp, phase, dx):
    """Yield nominal candidate index, dot within line and X trigger decision."""
    yield 0, 0, True
    delay = pixels * (2 if dx <= 512 else 1)
    if h0 < delay or span + 2 < delay:
        return
    yield 1, h0, True
    # Invert the accumulator for each crossing. A large step can jump
    # over the entire first eight-byte group of a block in one dot.
    period = pixels * 1024
    crossings = ((span + 2 - delay) * dx + phase) // period
    for j in range(1, crossings + 1):
        target = j * period - phase
        t = (target + dx - 1) // dx
        yield j + 1, h0 + t, t * dx - target < 8192 // bpp


def clock_interval(elapsed, count_per_line, ppm):
    """Clock-rate contribution to Count uncertainty over elapsed VI lines."""
    ticks = elapsed * count_per_line
    error = ticks * ppm / 1_000_000
    return [ticks - error, ticks + error]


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


def predict(registers, *, read=None, previous=None, coverage=None,
            schedule_line=None, count_per_line=NTSC_COUNT_PER_LINE, ppm=0):
    """Predict completed reads, without arbitration or late bank changes.

    read(byte_address) supplies a group, including its hidden byte.
    previous is a sequence of 128 diagnostic slots. Without it, retained
    values are unknown. coverage(address, bytes_per_pixel) returns whether
    the entire 8-byte group is fully covered, for mode 1 address-only use.
    schedule_line selects a zero-based active line for a timing estimate.
    ppm is a symmetric rate uncertainty around Count ticks per VI line.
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
    if schedule_line is not None and not 0 <= schedule_line < lines:
        raise ValueError("schedule line outside active field")
    if not math.isfinite(count_per_line) or count_per_line <= 0 or not 0 <= ppm < 1_000_000:
        raise ValueError("expected positive Count per line and 0 <= ppm < 1000000")
    clocks = (registers.get("h_sync", 3093) & 4095) + 1
    schedule = []
    warnings = []
    if origin % 8 or pitch % 8:
        warnings.append("unaligned row bases can change bank selection and split transfers")
    if h0 < 48 or h1 > 768 or span < 32 or v0 < 32 or v1 > 511:
        warnings.append("window outside the main sweep, including possible blanking or line wrap")
    if dx < 192 or dx * bpp > (2048, 1280, 4096, 4096)[mode]:
        warnings.append("scale outside the original sweep limits, fetches may be incomplete")
    if pitch < 32:
        warnings.append("narrow pitch outside the sweep")
    if ((ctrl & ~0x1031f) != 0x3000 or registers.get("h_sync", 3093) != 3093
            or registers.get("v_sync", 525) != 525):
        warnings.append("nonstandard control or timing outside the sweep")

    block = (32, 32, 64, 128)[mode]
    pixels = block // bpp
    sources = [None] * 32
    row = origin
    frac = v & 1023
    for line in range(lines):
        start = row + (u >> 10) * bpp
        phase = (start % 8 // bpp) * 1024 + (u & 1023)
        # Best effort for unaligned rows. A whole-pixel displacement of
        # the row can reverse bank parity after block 1. Crossing an
        # eight-byte boundary with the initial X offset cancels the flip.
        flip = row % 8 >= bpp and start // 8 == row // 8
        base = start & ~7
        last_dot = None
        for k, dot, triggered in opportunities(h0, span, pixels, bpp, phase, dx):
            bank = 0 if k & 1 else 16
            if flip and k >= 2:
                bank = 16 - bank
            if line == schedule_line:
                entry = dict(k=k, dot=dot, dots_to_end=h1 - dot, bank=bank // 16,
                             base=base if triggered else None,
                             count=clock_interval(4 * dot / clocks, count_per_line, ppm),
                             gap_rcp=None, unique_bytes=0)
                schedule.append(entry)
                if triggered:
                    if last_dot is not None:
                        gap = clock_interval(4 * (dot - last_dot) / clocks, count_per_line, ppm)
                        entry["gap_rcp"] = [ticks * 4 / 3 for ticks in gap]
                    last_dot = dot
                    footprint = set()
            if not triggered:
                continue
            # Address advances only on a trigger. Bank parity follows k.
            center = base
            base += block

            def put(lane, delta, first=0, end=block // 8):
                source = (center + delta * pitch) & ~7
                for i in range(first, end):
                    sources[bank + (lane + i) % 16] = source + 8 * i
                    if line == schedule_line:
                        footprint.add(source + 8 * i)
                if line == schedule_line:
                    entry["unique_bytes"] = 8 * len(footprint)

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
    result = dict(warnings=warnings, lines=lines, sources=sources, slots=slots)
    if schedule_line is not None:
        result["schedule"] = schedule
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("ctrl", "origin", "width", "h-video", "v-video", "x-scale", "y-scale"):
        parser.add_argument("--" + key, type=lambda s: int(s, 0), required=True)
    parser.add_argument("--previous", type=Path, help="previous prediction or snapshot JSON with slots")
    parser.add_argument("--rdram", type=Path, help="big-endian RDRAM dump starting at physical zero")
    parser.add_argument("--hidden", type=Path, help="one packed hidden byte per eight RDRAM bytes")
    parser.add_argument("--cpu-written", action="store_true", help="infer hidden bits from CPU word stores")
    parser.add_argument("--coverage", choices=("full", "partial"), help="uniform mode 1 assumption without a dump")
    parser.add_argument("--schedule-line", type=int, help="show opportunities for this active line (from zero)")
    parser.add_argument("--count-per-line", type=float, default=NTSC_COUNT_PER_LINE,
                        help="measured CP0 Count ticks per line (default nominal NTSC)")
    parser.add_argument("--ppm", type=float, default=0, help="clock ratio uncertainty in either direction")
    args = parser.parse_args()
    if args.schedule_line is None and (args.ppm or args.count_per_line != NTSC_COUNT_PER_LINE):
        parser.error("clock options require --schedule-line")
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

        result = predict(vars(args), read=read, previous=previous, coverage=coverage,
                         schedule_line=args.schedule_line, count_per_line=args.count_per_line, ppm=args.ppm)
        if not read and previous is None:
            del result["slots"]
        print(json.dumps(result, indent=2))
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
