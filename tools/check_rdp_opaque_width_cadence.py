#!/usr/bin/env python3
"""Decode the opaque RDP cadence and framebuffer word-alignment packets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MAGIC = 0x4f574331
GEOMETRY = ((24, 16), (48, 8), (48, 16))
MASKS = (0, 0x40, 0x30, 0x70)
GROUPS, GAPS, CUT_DELAY = 12, (8192, 16384), 512
CUTS = tuple(range(0, GROUPS, 3))
COMMAND_BASES = (0x320000, 0x200000)
PRIMING_BYTES = 22 * 8
END_OFFSETS = tuple((i + 1) * (8 + 4 * 44 * 4) + 8 * (i == GROUPS - 1)
                    for i in range(GROUPS))
ARMS = tuple((gap, width, height, near, mask) for gap in GAPS for width, height in GEOMETRY
             for near in (False, True) for mask in MASKS)
ORDER = tuple(range(len(ARMS))) + tuple(reversed(range(len(ARMS))))
ROW = struct.Struct(f">{4 + 2 * GROUPS + 5 * len(CUTS) + 16}I")
SIZE = 16 + len(ORDER) * ROW.size
CLEAR_COLOR, GREEN_PAIR, FAR = 0x22232223, 0x07c107c1, 0xfffcfffc
COLOR_HASHES = {(24, 16): 0x0a7169c5, (48, 8): 0x0991adc5, (48, 16): 0x01c6a5c5}
Z_HASHES = {(24, 16): 0xf4267bc5, (48, 8): 0xac7febc5, (48, 16): 0xfa44f9c5}
TIMINGS = ("cursor_count", "dp_count", "current_to_dp")
ALIGNMENT_MAGIC = 0x4f574132
ALIGNMENT_ARMS = ((8, False), (8, True), (10, False), (10, True))
ALIGNMENT_VISITS = 8
ALIGNMENT_ORDER = tuple(arm for visit in range(ALIGNMENT_VISITS)
                        for arm in (range(4) if visit % 2 == 0 else reversed(range(4))))
ALIGNMENT_ROW = struct.Struct(f">{ROW.size // 4 + 7}I")


def groups(words, size):
    return [words[i:i + size] for i in range(0, len(words), size)]


def decode_arm(words, arm, gap, primed):
    ends = tuple(primed + offset for offset in END_OFFSETS)
    if words[:3] != (arm, primed, primed) or words[3] & 0x20:
        raise ValueError(f"Priming commands missed their cut in arm {arm}: {words[:4]}")
    end_words = 4 + 2 * GROUPS
    offers = groups(words[4:end_words], 2)
    cuts = groups(words[end_words:-16], 5)
    if any(not i * gap <= lo <= hi <= i * gap + 192 for i, (lo, hi) in enumerate(offers)):
        raise ValueError(f"END deadlines diverged in arm {arm}: {offers}")
    for i, (lo, hi, cursor, end, mi) in zip(CUTS, cuts, strict=True):
        due = i * gap + CUT_DELAY
        if not (due <= lo <= hi <= due + 192 and end == ends[i]
                and primed <= cursor <= end and cursor % 8 == 0 and not mi & 0x20):
            raise ValueError(f"Invalid scheduled cursor cut in arm {arm}: {i}, {lo, hi, cursor, end, mi}")
    (c_lo, c_hi, d_lo, d_hi, current, end, status, mi, sp, *_) = words[-16:]
    if (current != ends[-1] or end != current or status != 0x80 or not mi & 0x20 or sp & 0xf != 1
            or not offers[-1][1] <= c_lo <= c_hi <= d_hi < 2000000
            or not offers[-1][1] <= d_lo <= d_hi):
        raise ValueError(f"Terminal CURRENT and raw MI did not retire in arm {arm}: {words[-16:-7]}")
    rises = [d_lo - c_hi, d_hi - c_lo]
    return dict(gap=gap, offers=offers,
                     cuts=[dict(group=i, clock=[lo, hi], current=cursor, end=end, raw_mi=mi,
                                unread=end - cursor)
                           for i, (lo, hi, cursor, end, mi) in zip(CUTS, cuts, strict=True)],
                     cursor_count=[c_lo - offers[-1][1], c_hi - offers[-1][0]],
                     dp_count=[d_lo - offers[-1][1], d_hi - offers[-1][0]],
                     current_to_dp=rises, current=current, end=end, status=status, mi=mi, sp=sp,
                     images=list(words[-7:]))

def packet_primed(raw):
    primed, = struct.unpack_from(">I", raw, 20)
    if primed - PRIMING_BYTES not in COMMAND_BASES:
        raise ValueError("Unexpected command buffer address")
    return primed


def decode(raw):
    if len(raw) != SIZE or struct.unpack_from(">4I", raw) != (MAGIC, 1, len(ORDER), ROW.size // 4):
        raise ValueError(f"Incomplete cadence packet {raw[:16].hex()}")
    primed = packet_primed(raw)
    rows = []
    for arm, words in zip(ORDER, ROW.iter_unpack(raw[16:]), strict=True):
        gap, width, height, near, mask = ARMS[arm]
        row = decode_arm(words, arm, gap, primed)
        clear_z = 0 if near else FAR
        z_enabled = not mask & 0x30
        rejected = near and z_enabled
        expected_color = 0xc786f5c5 if rejected else COLOR_HASHES[width, height]
        if near:
            expected_depth = 0x9b7ffdc5
        else:
            expected_depth = Z_HASHES[width, height] if z_enabled else 0x19349dc5
        signature = row["images"]
        expected = [expected_color, expected_depth, CLEAR_COLOR if rejected else GREEN_PAIR,
                    0x14801480 if z_enabled and not near else clear_z,
                    CLEAR_COLOR, CLEAR_COLOR, clear_z]
        if signature != expected:
            raise ValueError(f"Unexpected color, compressed depth or guards in arm {arm}: {signature}")
        rows.append(dict(row, width=width, height=height, near=near, mask=mask))
    return rows


def subtract(a, b):
    """Keep both ends of the CPU sampling aperture in a signed difference."""
    return [a[0] - b[1], a[1] - b[0]]


def timing_contrasts(rows):
    contrasts = []
    visits = (rows[:len(ARMS)], rows[len(ARMS):][::-1])
    for visit, ordered in enumerate(visits):
        for i in range(0, len(ordered), 4):
            on, no_read, no_depth, neither = ordered[i:i + 4]
            with_z = {key: subtract(on[key], no_read[key]) for key in TIMINGS}
            without_z = {key: subtract(no_depth[key], neither[key]) for key in TIMINGS}
            interaction = {key: subtract(with_z[key], without_z[key]) for key in TIMINGS}
            unread = [[cut["unread"] for cut in row["cuts"]]
                      for row in (on, no_read, no_depth, neither)]
            contrasts.append(dict(visit=visit, gap=on["gap"], width=on["width"], height=on["height"],
                                  near=on["near"], image_read_with_z=with_z,
                                  image_read_without_z=without_z, interaction=interaction,
                                  unread_by_arm=unread))
    return contrasts


def width_contrasts(contrasts):
    # Hold the span count fixed and double the covered width.
    groups = {(c["visit"], c["gap"], c["near"], c["width"]): c
              for c in contrasts if c["height"] == 16}
    return [dict(visit=visit, gap=gap, near=near, without_z={
                key: subtract(groups[visit, gap, near, 48]["image_read_without_z"][key],
                              narrow["image_read_without_z"][key]) for key in TIMINGS})
            for (visit, gap, near, width), narrow in groups.items() if width == 24]


def timing_issues(contrasts, widths):
    """Check the resolved directions of the physical contrasts on this ROM."""
    issues = []
    for arm in contrasts:
        if arm["near"] or (arm["width"], arm["height"]) != (24, 16):
            continue
        unread = arm["unread_by_arm"][0]
        if arm["gap"] == GAPS[0]:
            if unread[0] != 312 or not all(a < b for a, b in zip(unread, unread[1:])):
                issues.append(f"Visit {arm['visit']}: fast image+Z arm lacks accumulating unread work ({unread})")
        elif unread != [312] * len(CUTS):
            issues.append(f"Visit {arm['visit']}: slow image+Z arm lost the 312-byte control ({unread})")
    for arm in widths:
        if not arm["near"] and arm["gap"] == GAPS[1] and arm["without_z"]["dp_count"][0] <= 0:
            issues.append(f"Visit {arm['visit']}: slow width increase without Z did not resolve above zero")
    for arm in contrasts:
        if arm["near"] or arm["gap"] != GAPS[1] or arm["height"] != 16:
            continue
        lo, hi = arm["interaction"]["dp_count"]
        if (arm["width"] == 24 and lo <= 0) or (arm["width"] == 48 and hi >= 0):
            issues.append(f"Visit {arm['visit']}: unresolved or reversed {arm['width']}×16 read × Z interaction")
    return issues


def analyze(raw):
    rows = decode(raw)
    contrasts = timing_contrasts(rows)
    widths = width_contrasts(contrasts)
    return dict(packet_sha256=sha256(raw).hexdigest(), rows=rows, contrasts=contrasts,
                width_contrasts=widths, timing_issues=timing_issues(contrasts, widths))


def alignment_color_hash(x):
    """Hash the expected two shaded footprints and every clear color word."""
    h = 2166136261
    for y in range(112):
        painted_row = 16 <= y < 32 or 80 <= y < 96
        for column in range(0, 256, 2):
            word = GREEN_PAIR if painted_row and x <= column < x + 24 else CLEAR_COLOR
            h = ((h ^ word) * 16777619) & 0xffffffff
    return h


def analyze_alignment(raw):
    if (len(raw) != 16 + len(ALIGNMENT_ORDER) * ALIGNMENT_ROW.size
            or struct.unpack_from(">4I", raw) != (ALIGNMENT_MAGIC, 1, len(ALIGNMENT_ORDER), ALIGNMENT_ROW.size // 4)):
        raise ValueError(f"Incomplete word-alignment packet {raw[:16].hex()}")
    primed = packet_primed(raw)
    rows = []
    gap = GAPS[1]
    hashes = {x: alignment_color_hash(x) for x in (8, 10)}
    for index, (arm, words) in enumerate(zip(ALIGNMENT_ORDER, ALIGNMENT_ROW.iter_unpack(raw[16:]), strict=True)):
        x, read = ALIGNMENT_ARMS[arm]
        origin, vi_control, beam, coverage_a, coverage_b, left_a, left_b = words[-7:]
        trial = decode_arm(words[:-7], arm, gap, primed)
        expected = [hashes[x], 0x19349dc5, GREEN_PAIR, FAR, CLEAR_COLOR, CLEAR_COLOR, FAR]
        if (trial["images"] != expected or (coverage_a, coverage_b) != (384, 384)
                or (left_a, left_b) != (CLEAR_COLOR, CLEAR_COLOR)):
            raise ValueError(f"Arm {index}: shifted color coverage, clear depth or canary mismatch")
        if origin % gap or vi_control:
            raise ValueError(f"Arm {index}: expected an aligned Count origin with scanout disabled")
        c_lo, c_hi, d_lo, d_hi = words[-23:-19]
        trial.update(visit=index // 4, origin=origin, vi_control=vi_control, beam=beam,
                     current_bracket=[c_lo, c_hi], raw_dp_bracket=[d_lo, d_hi], x=x, image_read=read,
                     covered_pixels=[coverage_a, coverage_b], left_guards=[left_a, left_b],
                     words_per_span=(x + 23) // 4 - x // 4 + 1)
        rows.append(trial)

    contrasts = []
    for visit, arms in enumerate(groups(rows, 4)):
        samples = {(row["x"], row["image_read"]): row for row in arms}
        off = {key: subtract(samples[10, False][key], samples[8, False][key]) for key in TIMINGS}
        on = {key: subtract(samples[10, True][key], samples[8, True][key]) for key in TIMINGS}
        interaction = {key: subtract(on[key], off[key]) for key in TIMINGS}
        contrasts.append(dict(visit=visit, shift_read_off=off, shift_read_on=on, read_only_shift=interaction))
    timing_issues = [
        f"Visit {trial['visit']}: X=10 shift did not resolve above zero for {mode} at {stage}"
        for trial in contrasts
        for mode in ("shift_read_off", "shift_read_on")
        for stage in ("cursor_count", "dp_count")
        if trial[mode][stage][0] <= 0
    ]
    return dict(packet_sha256=sha256(raw).hexdigest(), rows=rows, contrasts=contrasts,
                timing_issues=timing_issues)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check-timing", action="store_true",
                        help="require the qualified backlog and signed timing contrasts")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        report = analyze_alignment(raw) if raw[:4] == struct.pack(">I", ALIGNMENT_MAGIC) else analyze(raw)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))
    if args.check_timing and report["timing_issues"]:
        parser.exit(1)


if __name__ == "__main__":
    main()
