#!/usr/bin/env python3
"""Show signed CPU/VI offsets from a suite transcript or recompute a raw reading."""

import argparse
from fractions import Fraction
from math import ceil, floor
from pathlib import Path
import struct

if __package__:
    from . import check_boot_phase, check_boot_retrace_si, check_text
else:
    import check_boot_phase, check_boot_retrace_si, check_text


NTSC_HZ = 48681818
PAL_HZ = 49656530
EARLY_CLOCK_ID = 19
LATE_CLOCK_ID = 65535
LEGACY_LATE_CLOCK_ID = 3999


def signed(word):
    return word - (1 << 32) if word >= 1 << 31 else word


def reading(fields, low, high, vi_hz=NTSC_HZ):
    if not 0 < low <= high < 1 << 24:
        raise ValueError("Invalid elapsed Count bracket")
    ticks = Fraction(46875000 * fields * 263 * 3094, vi_hz)
    a, b = ((count / ticks - 1) * 10**9 for count in (low, high))
    return floor((a + b + 1) / 2), floor(a), ceil(b)


def live_reading(raw):
    if len(raw) < 32:
        raise ValueError("Missing VCR1 header")
    magic, version, test, flags, count, fields, pairs, disjoint = struct.unpack_from(">8I", raw)
    if (magic, flags, fields, pairs, count) != (0x56435231, 0, 7, 128, 7 * 263 + 128):
        raise ValueError("Incomplete or unsupported VCR1 capture")
    if version == 1:
        offset, vi_hz = 32, NTSC_HZ
    elif version == 2 and len(raw) >= 48:
        offset = 48
        tv, vi_hz, lines, clocks = struct.unpack_from(">4I", raw, 32)
        if (tv, vi_hz) not in ((0, PAL_HZ), (1, NTSC_HZ)) or (lines, clocks) != (263, 3094):
            raise ValueError("Unexpected VCR1 clock reference")
    else:
        raise ValueError("Unsupported VCR1 version")
    if test not in (EARLY_CLOCK_ID, LEGACY_LATE_CLOCK_ID, LATE_CLOCK_ID):
        raise ValueError("Unexpected VCR1 test")
    if len(raw) != offset + 112 + count * 16:
        raise ValueError("Wrong VCR1 packet length")
    regs = struct.unpack_from(">28I", raw, offset)
    for bank in (regs[:14], regs[14:]):
        if (bank[0], bank[2], bank[3], *bank[6:11], *bank[12:]) != (
                0x13016, 320, 1023, 525, 3093, 0x0c150c15, 0, 0x002501ff, 512, 1024):
            raise ValueError("Unexpected VI geometry")
    edges = list(struct.iter_unpack(">4I", raw[offset + 112:]))
    start = edges[0][0]
    last = 0
    for i, (lo, hi, before, after) in enumerate(edges):
        if (before not in range(0, 525, 2) or after != (before + 2) % 526
                or (i and edges[i - 1][3] != before)
                or not last <= (lo - start) % 2**32 <= (hi - start) % 2**32 < 1 << 23):
            raise ValueError(f"Invalid edge {i}")
        last = (hi - start) % 2**32
    spans = list(zip(edges[:pairs], edges[-pairs:], strict=True))
    lows = [(b[0] - a[1]) % 2**32 - 1 for a, b in spans]
    highs = [(b[1] - a[0]) % 2**32 + 1 for a, b in spans]
    if disjoint != (max(lows) > min(highs)):
        raise ValueError("Inconsistent interval flag")
    lo, hi = (min(lows), max(highs)) if disjoint else (max(lows), min(highs))
    return test, reading(fields, lo, hi, vi_hz)


def boot_reading(phase_raw, retrace_raw):
    phase = check_boot_phase.decode_suite(phase_raw)
    retrace = check_boot_retrace_si.decode(retrace_raw)
    t = retrace["trials"]["cold"]
    if (phase["version"] != 3 or phase["tv"] != retrace["tv"] or check_boot_phase.check_suite(phase)
            or check_boot_retrace_si.functional(retrace) or phase["epoch"] != t["epoch"]
            or any(phase["points"][key] != t[key] for key in ("wrap_before", "wrap_after"))):
        raise ValueError("Need matching valid cold #1353 and #1354 packets")
    start = t["wrap_before"]["count"][0], t["wrap_after"]["count"][1]
    end = phase["tail_wrap"]
    fields = phase["fields"] + sum(f["ack"][0] >= start[1] for f in t["fields"][:t["events"]])
    vi_hz = PAL_HZ if phase["tv"] == 0 else NTSC_HZ
    return reading(fields, end[0] - start[1] - 1, end[1] - start[0] + 1, vi_hz)


def describe(words):
    mid, lo, hi = words
    if not lo <= mid <= hi:
        raise ValueError("Clock estimate outside its interval")
    return f"{mid / 1000:+.3f} ppm [{lo / 1000:+.3f}, {hi / 1000:+.3f}]"


def suite(rows):
    late_id = LATE_CLOCK_ID if LATE_CLOCK_ID in rows else LEGACY_LATE_CLOCK_ID
    if LATE_CLOCK_ID in rows and LEGACY_LATE_CLOCK_ID in rows:
        raise ValueError("Report contains both the current and retired late CPU/VI observations")
    lines = []
    observations = {}
    for test in (175, 174, EARLY_CLOCK_ID, late_id):
        if test not in rows or rows[test][0] == "PENDING":
            continue
        kind, words, name = rows[test]
        if kind != "OBSERVED":
            lines.append(f"#{test} {kind} ({words[0]:08x})")
        elif test == 175:
            lines.append(f"#175 boot to suite start {words[0]} ms")
        else:
            observations[test] = tuple(map(signed, words))
            lines.append(f"#{test} {name.split()[0]} {describe(observations[test])}")
    # RUN retains other rows. Only compare endpoints from complete suite reports.
    if (EARLY_CLOCK_ID in observations and late_id in observations
            and all(row[0] != "PENDING" for row in rows.values())):
        a, b, c = observations[EARLY_CLOCK_ID]
        x, y, z = observations[late_id]
        lines.append(f"#{late_id} minus #{EARLY_CLOCK_ID} " + describe((x - a, y - c, z - b)))
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--suite", type=Path, help="Default or ALL transcript, excluding individual reruns")
    inputs.add_argument("--live", type=Path, help="RAW 19 or RAW 65535 packet (including archived RAW 3999)")
    inputs.add_argument("--boot", type=Path, nargs=2, metavar=("PHASE", "RETRACE"),
                        help="RAW 1353 and RAW 1354 from the same boot")
    args = parser.parse_args()
    try:
        if args.live:
            test, values = live_reading(args.live.read_bytes())
            print(f"#{test}", describe(values))
        elif args.boot:
            print("#174", describe(boot_reading(*(p.read_bytes() for p in args.boot))))
        else:
            for generation, rows in check_text.batches(args.suite.read_text()):
                print(f"Generation {generation}")
                print("\n".join(suite(rows)) or "No clock observations")
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
