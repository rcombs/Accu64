#!/usr/bin/env python3
"""Decode ordered RGB555, stored coverage, and donor-word controls."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">16I")
ROW = Struct(">14I144H")
TAGGED_ROW = Struct(">14I192H")
X, WIDTH, HEIGHT = 16, 16, 3
PITCH, VISITS, MODES = 256, 2, 32
DONOR_Y, FIRST_Y, SECOND_Y = 8, 12, 16
READ, SHIFT, BLUE, SYNC, HALO = 1, 2, 4, 8, 16
MI_DP, BUSY = 0x20, 0x742
RGB_MASK, COVERAGE_HIGH = 0xfffe, 1
ROLES = ("donor", "first", "second")
REVERSE, TRAILING, LEADING = 4, 8, 16
NEIGHBOR_WORDS = (X - 8, X - 4, X + WIDTH, X + WIDTH + 4)
TARGET_ROLES = (("first", FIRST_Y), ("second", SECOND_Y))


def rgb(value):
    return value >> 11, (value >> 6) & 31, (value >> 1) & 31


def green(x, y):
    return 16 + (3 * y + 5 * (x // 4) + x % 4) % 16


def first_pixel(mode):
    return X + (4 if mode & SHIFT else 0)


def unpack_grids(words):
    pos = 0
    grids = {}
    for role in ROLES:
        grids[role] = [words[i:i + WIDTH] for i in range(pos, pos + WIDTH * HEIGHT, WIDTH)]
        pos += WIDTH * HEIGHT
    return grids


def classify(raw, enabled, mode):
    """Classify by RGB, with coverage kept as a separate witness."""
    channel = 2 if mode & BLUE else 0
    counts = Counter()
    for role in ("first", "second"):
        for row, read_row in zip(raw[role], enabled[role], strict=True):
            for i, (pixel, dst) in enumerate(zip(row, read_row, strict=True)):
                color = rgb(pixel)
                if pixel & RGB_MASK == dst & RGB_MASK:
                    kind = "destination_rgb"
                elif color[channel] and sum(color) == color[channel]:
                    kind = "donor_rgb"
                else:
                    kind = "other_rgb"
                counts[kind] += 1
                if pixel & COVERAGE_HIGH:
                    counts["high_coverage"] += 1
                if (first_pixel(mode) + i) // 4 & 1:
                    counts["odd_word_" + kind] += 1
                else:
                    counts["even_word_" + kind] += 1
    return dict(counts)


def read_enabled_witness(mode, grids, tagged=False):
    shift = 1 if not tagged and mode & BLUE else 11
    if any(v != (9 + 2 * (i % 4)) << shift for row in grids["donor"] for i, v in enumerate(row)):
        return False
    if not mode & READ:
        return True
    for role, start_y in (("first", FIRST_Y), ("second", SECOND_Y)):
        for y, row in enumerate(grids[role], start_y):
            for x, v in enumerate(row, first_pixel(mode)):
                g = green(x, y)
                if v & ~0x7c0 or not g // 2 <= v >> 6 <= (g + 1) // 2:
                    return False
    return True


def maps_differ(a, b, left=0, right=0, width=WIDTH):
    return sum(v != w for role in ("first", "second")
               for ar, br in zip(a[role], b[role], strict=True)
               for v, w in zip(ar[left:left + width], br[right:right + width], strict=True))


def neighbor_words(values, donor, pitch, mode):
    words, valid = [], True
    for row in range(HEIGHT):
        for word, x in enumerate(NEIGHBOR_WORDS):
            side = "leading" if word < 2 else "trailing"
            position = ("outer", "inner", "inner", "outer")[word]
            palette = bool(mode & (LEADING if word < 2 else TRAILING))
            red = 4 + 16 * (word >= 2) + 8 * palette
            green = 4 + 12 * (word % 2) + 2 * row
            first = row * WIDTH + 4 * word
            pixels = values[first:first + 4]
            valid &= pixels == tuple((red << 11) | (green << 6) | ((6 + 4 * lane) << 1) for lane in range(4))
            words.append(dict(row=DONOR_Y + row, x=x, side=side, position=position,
                              address=donor + 2 * ((DONOR_Y + row) * pitch + x), pixels=pixels))
    return words, valid


def tag_sources(words):
    sources = {}
    for word in words:
        for lane, pixel in enumerate(word["pixels"]):
            color = tuple(c // 2 for c in rgb(pixel))
            if color in sources:
                sources[color] = None
                continue
            sources[color] = dict(side=word["side"], position=word["position"], row=word["row"],
                                  word=word["address"], halfword=word["address"] + 2 * lane, lane=lane)
    return sources


def directed_map(row, enabled, color_base, pitch):
    sources = tag_sources(row["neighbors"])
    grids, reference = row["grids"], enabled["grids"]
    ordered, counts, patterns = {}, Counter(), {}
    for role, y0 in TARGET_ROLES:
        ordered[role] = []
        families = []
        for y, pixels in enumerate(grids[role]):
            out = []
            y_addr = color_base + 2 * ((y0 + y) * pitch + first_pixel(row["mode"]))
            for x, pixel in enumerate(pixels):
                address = y_addr + 2 * x
                color = rgb(pixel)
                source = sources.get(color)
                donor = rgb(grids["donor"][y][x])
                if source is not None:
                    family = source["side"] + "_" + source["position"]
                elif color == rgb(reference[role][y][x]):
                    family = "destination_rgb"
                elif color == donor:
                    family = "donor_readback_rgb"
                elif all(v // 2 <= c <= (v + 1) // 2 for c, v in zip(color, donor, strict=True)):
                    family = "donor_rgb"
                else:
                    family = "other_rgb"
                counts[family] += 1
                counts[("odd_" if address & 8 else "even_") + family] += 1
                counts["high_coverage"] += pixel & COVERAGE_HIGH
                families.append((family, bool(address & 8)))
                out.append(dict(address=address, rgb=color, coverage_high=pixel & COVERAGE_HIGH,
                                family=family, tag=source))
            ordered[role].append(out)
        if all(f.startswith(("leading_", "trailing_")) for f, _ in families):
            patterns[role] = "neighbor_only"
        elif all(f == "donor_rgb" if odd else f.startswith(("leading_", "trailing_")) for f, odd in families):
            patterns[role] = "alternating"
        elif all(f == "donor_readback_rgb" for f, _ in families):
            patterns[role] = "donor_readback_only"
        elif all(f == "destination_rgb" for f, _ in families):
            patterns[role] = "destination_only"
        else:
            patterns[role] = "mixed"
    return ordered, dict(counts), patterns


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("RGB latch header length")
    h = HEADER.unpack_from(raw)
    tagged = h[0] == 0x52304541
    layout = TAGGED_ROW if tagged else ROW
    if len(raw) != HEADER.size + VISITS * MODES * layout.size:
        raise ValueError("RGB latch packet length")
    if h[0] not in (0x52304539, 0x52304541) or h[1:3] != (1, 1) or h[5] != layout.size:
        raise ValueError("RGB latch magic, version, ready or stride")
    flags, complete, stride, list_start, color, donor, texture, pitch = h[3:11]
    control, h_start, v_start, read_mode, force_mode = h[11:]
    errors = []
    if (pitch, control, h_start, v_start, read_mode, force_mode) != (
            PITCH, 0, 0, 0x03ff0000, 0x005041c8, 0x00504188):
        errors.append("VI state, pitch or mode words")
    if any(address & 7 or not 0 < address < 0x800000 for address in (list_start, color, donor, texture)):
        errors.append("Physical bases")
    rows = []
    for index, words in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        visit, mode = divmod(index, MODES)
        (sequence, marked_mode, errors_at_row, end, current, status, mi, ack, guards, tex, cmds,
         offer, done, alternating) = words[:14]
        grids = unpack_grids(words[14:158])
        addresses = {name: [base + 2 * (row * pitch + x) for row in range(y, y + HEIGHT)]
                     for name, base, y, x in (("donor", donor, DONOR_Y, X),
                                              ("first", color, FIRST_Y, first_pixel(mode)),
                                              ("second", color, SECOND_Y, first_pixel(mode)))}
        rows.append(dict(visit=visit, mode=mode, sequence=sequence, flags=errors_at_row, end=end, current=current,
                         status=status, mi=mi, ack=ack, guards=guards, texture_hash=tex, command_hash=cmds,
                         offer_count=offer, done_count=done, elapsed_count=(done - offer) & 0xffffffff,
                         alternating=alternating, addresses=addresses, grids=grids))
        if not sequence:
            continue
        if mode != marked_mode or end != list_start + 0x298 or current != end or not mi & MI_DP or ack & MI_DP:
            errors.append(f"{visit}/{mode}: mode, CURRENT or raw/acknowledged DP")
        if status & BUSY or guards or tex != 0x32ee6685 or not 0 < (done - offer) & 0xffffffff < 1800000:
            errors.append(f"{visit}/{mode}: pending DP, surface or texture guard")
        if not read_enabled_witness(mode, grids, tagged):
            errors.append(f"{visit}/{mode}: donor or enabled destination colors")
        if tagged:
            tags, valid = neighbor_words(words[158:], donor, pitch, mode)
            rows[-1]["neighbors"] = tags
            if not valid:
                errors.append(f"{visit}/{mode}: untouched neighbor colors")
    if complete != VISITS * MODES or sorted(r["sequence"] for r in rows if r["sequence"]) != list(range(1, complete + 1)):
        errors.append("Visit sequence")

    for r in rows:
        visit, mode = r["visit"], r["mode"]
        color_bits = LEADING | TRAILING if tagged else BLUE | HALO
        same_commands = rows[(visit ^ 1) * MODES + (mode & ~color_bits)]
        if r["sequence"] and same_commands["sequence"] and r["command_hash"] != same_commands["command_hash"]:
            errors.append(f"{visit}/{mode}: command stream changed with donor contents or visit")

    totals = Counter()
    pairs = []
    for r in rows:
        if r["mode"] & READ or not r["sequence"]:
            continue
        i = r["visit"] * MODES + r["mode"]
        mode, grids = r["mode"], r["grids"]
        if rows[i | READ]["sequence"]:
            if tagged:
                ordered, classes, patterns = directed_map(r, rows[i | READ], color, pitch)
                r.update(ordered_sources=ordered, classes=classes, patterns=patterns)
            else:
                r["classes"] = classify(grids, rows[i | READ]["grids"], mode)
            totals.update(r["classes"])
        pair = dict(visit=r["visit"], mode=mode, alternating=r["alternating"])
        axes = (("physical_origin", SHIFT), ("reverse_donor", REVERSE),
                ("leading_recolor", LEADING), ("trailing_recolor", TRAILING)) if tagged else (
                ("physical_origin", SHIFT), ("donor", BLUE), ("continuity", SYNC), ("donor_halo", HALO))
        for axis, bit in axes:
            if mode & bit or not rows[i | bit]["sequence"]:
                continue
            # Compare only the overlapping 12 physical pixels when ColorImage moves.
            pair[axis] = maps_differ(grids, rows[i | bit]["grids"], 4, 0, WIDTH - 4) if bit == SHIFT else (
                maps_differ(grids, rows[i | bit]["grids"]))
        pairs.append(pair)
    return dict(sha256=sha256(raw).hexdigest(), profile="R0EA" if tagged else "R0E9",
                complete=complete, flags=flags, errors=errors, classification=dict(totals),
                list=list_start, color=color, donor=donor, texture=texture, pitch=pitch, stride=stride,
                video=[control, h_start, v_start], other_modes=[read_mode, force_mode], rows=rows, pairs=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="require a passing guest and functional packet")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    comparison = []
    for path in args.reference:
        reference = decode(path.read_bytes())
        if reference["flags"] or reference["errors"] or reference["profile"] != data["profile"]:
            parser.error(f"Invalid or different-profile physical reference {path}")
        differences = []
        for left, right in zip(data["rows"], reference["rows"], strict=True):
            a, b = left["grids"], right["grids"]
            if left["sequence"] and right["sequence"]:
                differences.append(dict(visit=left["visit"], mode=left["mode"],
                                        destination_count=maps_differ(a, b),
                                        donor_count=sum(x != y for ar, br in zip(a["donor"], b["donor"], strict=True)
                                                        for x, y in zip(ar, br, strict=True))))
        comparison.append(dict(sha256=reference["sha256"], differences=differences))
    data["reference_comparison"] = comparison
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["flags"] or data["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
