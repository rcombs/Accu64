#!/usr/bin/env python3
"""Decode sparse CURRENT cuts and independent DP IRQ timing for no-Z 0E draws."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">13I")
ROW = struct.Struct(">70I")
GEOMETRY_ROW = struct.Struct(">78I")
MODE_ROW = struct.Struct(">79I")
LENGTH_ROW = struct.Struct(">73I")
ALIGNMENT_ROW = struct.Struct(">79I")
ORIGIN_ROW = struct.Struct(">83I")
DIRECTION_ROW = struct.Struct(">85I16H")
MODES = (0x005041c8, 0x00552048)
MODE_COLOR_MISMATCH = 128
OBSERVERS = ("first_triangle", "first_upload", "last_triangle", "last_upload", "suffix", "terminal", "irq")
FACTORS = ("long_list", "narrow", "upload", "visible")
GROUP_BYTES = (6 * 44 + 10) * 4
DRAW_SLOT = 44 * 4
TRIANGLE_BYTES = 160
GROUPS = (2, 8)
ARMS = (1 << len(FACTORS)) * len(OBSERVERS)
SHAPES = ((96, 24), (48, 48), (48, 24))
GEOMETRY_OBSERVERS = (0, 5, 6)
GEOMETRY_EARLY = 4 * DRAW_SLOT + 16
GEOMETRY_ARMS = 2 * len(SHAPES) * len(GEOMETRY_OBSERVERS)


LENGTH_SHAPES = ((96, 24), (108, 27))
LENGTH_DRAWS = (12, 24, 48)
LENGTH_OBSERVERS = (0, 2, 5, 6)
LENGTH_ARMS = len(LENGTH_SHAPES) * len(LENGTH_DRAWS) * 2 * len(LENGTH_OBSERVERS)
LENGTH_CUTS = {0: GEOMETRY_EARLY, 2: GROUP_BYTES + GEOMETRY_EARLY}
ALIGNMENT_SHIFTS = (0, 1, 2, 4)
ALIGNMENT_ARMS = len(LENGTH_SHAPES) * len(ALIGNMENT_SHIFTS) * len(LENGTH_OBSERVERS)
ALIGNMENT_COLORS = ((0xd4ba9dc5, 0xdc239dc5, 0x8e2e8dc5),
                    (0xdd91bd25, 0x33d1a825, 0x8be0dd25))
ALIGNMENT_COMMANDS = (0xad2b25b5, 0x900a59b5)
ORIGIN_SHIFTS, ORIGIN_OFFSETS = (0, 4), (0, 8)
ORIGIN_ARMS = len(LENGTH_SHAPES) * len(ORIGIN_SHIFTS) * len(ORIGIN_OFFSETS) * len(LENGTH_OBSERVERS)
CADENCE_OFFSETS = tuple(range(0, 65, 8))
CADENCE_HOLDOUT = CADENCE_OFFSETS[-1]
CADENCE_ARMS = len(LENGTH_SHAPES) * len(CADENCE_OFFSETS) * len(LENGTH_OBSERVERS)
DIRECTION_MODES = (0x005041c8, 0x00504188)
READ_OFF_RGB = (0xec40, 0xec80, 0xf480, 0xf482, 0xfc80, 0xfcc0)
DIRECTION_OFFSETS = ((0, 8, 40, 56, 64), (0, 8, 64))
DIRECTION_PLACEMENTS = tuple((shape, offset) for shape, offsets in enumerate(DIRECTION_OFFSETS)
                             for offset in offsets)
DIRECTION_ARMS = len(DIRECTION_PLACEMENTS) * len(DIRECTION_MODES) * len(LENGTH_OBSERVERS)
DIRECTION_CONTROLS = (((0, 8), (40, 56), (0, 64)), ((0, 8), (0, 64)))
PARTIAL_CUTS = ("first_group_draw", "second_group_draw")
DIRECTION_CUTS = (*PARTIAL_CUTS, "terminal", "irq")
COLOR_FORMAT = 0xff1000ff
COLOR_PITCH = 512


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(span, origin):
    return [delta(span[0], origin[1]), delta(span[1], origin[0])]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def tap(data):
    return dict(count=[data[0], data[2]], value=data[1])


def state(data):
    lo, hi, start, end, current, status, mi, beam = data
    return dict(count=[lo, hi], start=start, end=end, current=current, status=status, mi=mi, beam=beam)


def location(offset, groups):
    if offset >= groups * GROUP_BYTES:
        return dict(region="end" if offset == groups * GROUP_BYTES + 8 else "full_sync")
    group, group_offset = divmod(offset, GROUP_BYTES)
    if group_offset >= 6 * DRAW_SLOT:
        return dict(region="upload_group", group=group, byte_in_group=group_offset - 6 * DRAW_SLOT)
    draw, slot_offset = divmod(group_offset, DRAW_SLOT)
    return dict(region="triangle" if slot_offset < TRIANGLE_BYTES else "triangle_padding",
                group=group, draw=draw, byte_in_slot=slot_offset)


def decode(raw):
    magic = raw[:4]
    origin_cross = magic == b"R0E6"
    cadence = magic == b"R0E7"
    direction = magic == b"R0E8"
    alignment = direction or cadence or origin_cross or magic == b"R0E5"
    length_sweep = magic == b"R0E4"
    crossover = magic == b"R0E3"
    geometry = crossover or magic == b"R0E2"
    if direction:
        arms, layout = DIRECTION_ARMS, DIRECTION_ROW
    elif cadence:
        arms, layout = CADENCE_ARMS, ORIGIN_ROW
    elif origin_cross:
        arms, layout = ORIGIN_ARMS, ORIGIN_ROW
    elif alignment:
        arms, layout = ALIGNMENT_ARMS, ALIGNMENT_ROW
    elif length_sweep:
        arms, layout = LENGTH_ARMS, LENGTH_ROW
    elif crossover:
        arms, layout = GEOMETRY_ARMS * len(MODES), MODE_ROW
    else:
        arms, layout = (GEOMETRY_ARMS, GEOMETRY_ROW) if geometry else (ARMS, ROW)
    if (len(raw) != HEADER.size + 2 * arms * layout.size or
            magic not in (b"R0E1", b"R0E2", b"R0E3", b"R0E4", b"R0E5", b"R0E6", b"R0E7", b"R0E8")):
        raise ValueError("Invalid no-Z 0E packet")
    (_, stride, total, complete, flags, base, color, depth, texture, scan, code,
     launch, step) = HEADER.unpack_from(raw)
    if (stride, total, code, launch, step) != (layout.size, 2 * arms, 0x801a8000, 1632, 256) or complete > total:
        raise ValueError("Unexpected no-Z 0E header")

    rows = []
    for i in range(complete):
        w = layout.unpack_from(raw, HEADER.size + i * stride)
        visit, long_list, narrow, upload, visible, observer, errors, words = w[:8]
        ordinal = i if i < arms else total - i - 1
        if crossover:
            ordinal, mode = divmod(ordinal, len(MODES))
            if w[78] != MODES[mode]:
                raise ValueError(f"Unexpected other modes at row {i}")
        if alignment:
            bits, slot = divmod(ordinal, len(LENGTH_OBSERVERS))
            if direction:
                placement, mode = divmod(bits, len(DIRECTION_MODES))
                expected_shape, origin_bytes = DIRECTION_PLACEMENTS[placement]
                expected_shift = 0
                if w[83] != DIRECTION_MODES[mode]:
                    raise ValueError(f"Unexpected image-read mode at row {i}")
            elif cadence:
                expected_shape, origin_index = divmod(bits, len(CADENCE_OFFSETS))
                expected_shift = 0
                origin_bytes = CADENCE_OFFSETS[origin_index]
            elif origin_cross:
                shape_shift, origin_index = divmod(bits, len(ORIGIN_OFFSETS))
                expected_shape, shift_index = divmod(shape_shift, len(ORIGIN_SHIFTS))
                expected_shift = ORIGIN_SHIFTS[shift_index]
                origin_bytes = ORIGIN_OFFSETS[origin_index]
            else:
                expected_shape, shift_index = divmod(bits, len(ALIGNMENT_SHIFTS))
                expected_shift = ALIGNMENT_SHIFTS[shift_index]
            shape, shift, draws, pixels, covered_rows, full_words, partial_words, base_color, base_commands = w[70:79]
            if (shape, shift, draws) != (expected_shape, expected_shift, 24):
                raise ValueError(f"Unexpected color alignment at row {i}")
            expected = (i // arms, 0, 0, 0, 0, LENGTH_OBSERVERS[slot])
        elif length_sweep:
            bits, slot = divmod(ordinal, len(LENGTH_OBSERVERS))
            shape_length, expected_visible = divmod(bits, 2)
            expected_shape, expected_length = divmod(shape_length, len(LENGTH_DRAWS))
            shape, draws, prefix = w[70:73]
            if (shape, draws) != (expected_shape, LENGTH_DRAWS[expected_length]):
                raise ValueError(f"Unexpected shape or draw count at row {i}")
            expected = (i // arms, int(draws == 48), 0, 0, expected_visible, LENGTH_OBSERVERS[slot])
        elif geometry:
            bits, slot = divmod(ordinal, len(GEOMETRY_OBSERVERS))
            shape, width, height, covered_rows, covered_words, partial_words, color_min, color_max = w[70:78]
            expected_shape, expected_visible = divmod(bits, 2)
            if (shape, width, height) != (expected_shape, *SHAPES[expected_shape]):
                raise ValueError(f"Unexpected geometry at row {i}")
            expected = (i // arms, 1, int(width == 48), 0, expected_visible, GEOMETRY_OBSERVERS[slot])
        else:
            bits, slot = divmod(ordinal, len(OBSERVERS))
            expected = (i // arms, bits >> 3, bits >> 2 & 1, bits >> 1 & 1, bits & 1, slot)
        if (visit, long_list, narrow, upload, visible, observer) != expected:
            raise ValueError(f"Unexpected no-Z 0E row {i}")
        epoch, edge_lo, previous_line, next_line = w[8:12]
        vi_control, h_start, v_start, origin, sp_before, sp_after, ai_len, pi_si = w[12:20]
        commands, tile, surface, z, pixel, background, guards, ack = w[20:28]
        gate, end, threshold, kind = w[28:32]
        offer = list(w[32:34])
        lo, current, start, accepted_end, status, mi, beam, hi = w[34:42]
        below, enter, equal, leave = (tap(w[j:j + 3]) for j in range(42, 54, 3))
        finish = state(w[62:70])
        groups = draws // 6 if length_sweep or alignment else GROUPS[long_list]
        row = dict(
            visit=visit, long_list=long_list, narrow=narrow, upload=upload, visible=visible,
            observer=OBSERVERS[observer], flags=errors, words=words, beam_edge=[edge_lo, epoch],
            initial_lines=[previous_line, next_line], vi=dict(control=vi_control, h_start=h_start,
                                                             v_start=v_start, origin=origin),
            sp=[sp_before, sp_after], ai_len=ai_len, pi_si=pi_si,
            commands=commands, texture=tile, color=surface, depth=z,
            pixel=pixel, background=background, guards=guards, ack=ack,
            gate=gate, end=end, threshold=threshold, kind=kind, offer=offer,
            active=dict(count=[lo, hi], start=start, end=accepted_end, current=current, status=status,
                        mi=mi, beam=beam),
            below=below, enter=enter, equal=equal, leave=leave,
            after=state(w[54:62]), final=finish,
        )
        if length_sweep or alignment:
            width, height = LENGTH_SHAPES[shape]
            name = {0: "first_group_draw", 2: "second_group_draw"}.get(observer, OBSERVERS[observer])
            row.update(shape=shape, width=width, height=height, draws=draws, observer=name)
            if length_sweep:
                row["prefix"] = prefix
            else:
                row.update(shift=shift, pixels=pixels, covered_rows=covered_rows,
                           full_words=full_words, partial_words=partial_words,
                           unshifted_color=base_color, unshifted_commands=base_commands)
                if shape == 0:
                    coverage = (2304, 24, 552, 48) if shift % 4 else (2304, 24, 576, 0)
                else:
                    coverage = (1512, 27, 378, 0) if shift == 2 else (1512, 27, 351, 54)
                expected_color = ALIGNMENT_COLORS[shape][shift % 4]
                if not errors and ((not direction or mode == 0) and base_color != expected_color or
                                   (base_commands, pixels, covered_rows, full_words, partial_words) !=
                                   (ALIGNMENT_COMMANDS[shape], *coverage)):
                    raise ValueError(f"Invalid color or command alignment witness at row {i}")
        if direction:
            row["other_modes"] = w[83]
            row["image_read"] = bool(w[83] & 0x40)
            row["palette"] = list(w[85:85 + w[84]])
            if not errors and (not 0 < w[84] <= 16 or len(set(row["palette"])) != w[84]
                               or pixel not in row["palette"] or any(w[85 + w[84]:])):
                raise ValueError(f"Invalid rendered color palette at row {i}")
            if not errors and not row["image_read"] and any(
                    (c & ~1) not in READ_OFF_RGB or (shape == 0 and not c & 1) for c in row["palette"]):
                raise ValueError(f"Invalid read-disabled color at row {i}")
        if origin_cross or cadence or direction:
            image_format, image_origin, first, end_pixel = w[79:83]
            row.update(origin_bytes=origin_bytes, image_format=image_format, color_origin=image_origin,
                       painted=[first, end_pixel])
            x, y = (14, 13) if shape else (16, 12)
            last_width = width - (4 * (height - 1) if shape else 0)
            first_expected = color + origin_bytes + y * COLOR_PITCH + (x + shift) * 2
            end_expected = first_expected + (height - 1) * COLOR_PITCH + last_width * 2
            if not errors and (image_format, image_origin, first, end_pixel) != (
                    COLOR_FORMAT, color + origin_bytes, first_expected, end_expected):
                raise ValueError(f"Invalid physical color image or footprint at row {i}")
        if geometry:
            row.update(shape=shape, width=width, height=height, covered_rows=covered_rows,
                       covered_words=covered_words, partial_words=partial_words, color_range=[color_min, color_max])
            if not errors and (covered_rows, covered_words, partial_words) != (height, width * height // 4, 0):
                raise ValueError(f"Invalid geometry coverage at row {i}")
        if crossover:
            row["other_modes"] = w[78]
        usable = not (errors & ~(MODE_COLOR_MISMATCH if crossover or direction else 0))
        if usable:
            offsets = (
                GEOMETRY_EARLY if geometry else 3 * DRAW_SLOT + 80, 6 * DRAW_SLOT,
                (groups - 1) * GROUP_BYTES + 3 * DRAW_SLOT + 80,
                (groups - 1) * GROUP_BYTES + 6 * DRAW_SLOT,
                groups * GROUP_BYTES, groups * GROUP_BYTES + 8,
            )
            if observer == len(OBSERVERS) - 1:
                expected_threshold = 0x20
            else:
                offset = LENGTH_CUTS.get(observer, offsets[observer]) if length_sweep or alignment else offsets[observer]
                expected_threshold = base + offset
            if ((words * 4, gate, end, threshold, kind) !=
                    (groups * GROUP_BYTES + 8, (epoch + launch) & 0xffffffff, base + words * 4,
                     expected_threshold, 0 if observer < 5 else observer - 4) or
                    (vi_control, h_start, v_start, origin) !=
                    (0x13016 if visible else 0, 0x006c02ec, 0x002501ff if visible else 0x03ff0000, scan) or
                    start != base or accepted_end != end or finish["current"] != end or
                    not finish["mi"] & 0x20 or ack & 0x21 or ai_len or pi_si or guards):
                raise ValueError(f"Invalid no-Z 0E witness at row {i}")
        if enter["count"][1]:
            row["launch_age"] = relative(offer, row["beam_edge"])
            row["arrival"] = relative([below["count"][0] or offer[0], enter["count"][1]], offer)
            if kind != 2:
                offset = enter["value"] - base
                row["landed"] = dict(offset=offset, past_target=enter["value"] - threshold,
                                     **location(offset, groups))
            if leave["count"][1]:
                row["dwell"] = [max(0, delta(equal["count"][0], enter["count"][1])),
                                delta(leave["count"][1], below["count"][0] or offer[0])]
        rows.append(row)

    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), total=total, complete=complete, flags=flags, base=base,
                color=color, depth=depth, texture=texture, scan=scan, code=code, launch=launch, step=step, rows=rows)


def indexed(data):
    factors = {"R0E8": ("other_modes", "shape", "origin_bytes"), "R0E2": ("shape", "visible"), "R0E3": ("other_modes", "shape", "visible"),
               "R0E4": ("shape", "draws", "visible"), "R0E5": ("shape", "shift"),
               "R0E6": ("shape", "shift", "origin_bytes"), "R0E7": ("shape", "origin_bytes")}.get(
        data.get("magic"), FACTORS)
    # A mode-specific color mismatch is a guest failure. An intact
    # device and aperture trace still supplies an independent timing cut.
    ignore = MODE_COLOR_MISMATCH if data.get("magic") in ("R0E3", "R0E8") else 0
    return {(r["visit"], *(r[k] for k in factors), r["observer"]): r
            for r in data["rows"] if not r["flags"] & ~ignore}


def match(a, b):
    if [line & 0x3fe for line in a["initial_lines"]] != [line & 0x3fe for line in b["initial_lines"]]:
        return None
    return intersection(a["launch_age"], b["launch_age"])


def comparisons(data):
    rows = indexed(data)
    if data.get("magic") == "R0E2":
        return geometry_comparisons(rows)
    if data.get("magic") == "R0E3":
        return mode_comparisons(rows)
    if data.get("magic") == "R0E4":
        return length_comparisons(rows)
    if data.get("magic") == "R0E5":
        return alignment_comparisons(rows)
    if data.get("magic") == "R0E6":
        return origin_comparisons(rows)
    if data.get("magic") == "R0E7":
        return cadence_comparisons(rows)
    if data.get("magic") == "R0E8":
        return direction_comparisons(rows)
    results = []
    for key, arm in rows.items():
        for bit, axis in enumerate(FACTORS, 1):
            if key[bit]:
                continue
            other_key = (*key[:bit], 1, *key[bit + 1:])
            other = rows.get(other_key)
            if other is None:
                continue
            launch = match(arm, other)
            exact = arm.get("landed") and other.get("landed") and (
                arm["landed"]["past_target"], arm["landed"]["region"]) == (
                other["landed"]["past_target"], other["landed"]["region"])
            changed_dwell = None
            if exact and "dwell" in arm and "dwell" in other:
                changed_dwell = difference(other["dwell"], arm["dwell"])
            results.append(dict(key=key, axis=axis, launch_overlap=launch,
                                arrival=difference(other["arrival"], arm["arrival"]), dwell=changed_dwell))
        if key[-1] == "terminal":
            irq = rows.get((*key[:-1], "irq"))
            if irq:
                results.append(dict(key=key, axis="irq_minus_terminal", launch_overlap=match(arm, irq),
                                    arrival=difference(irq["arrival"], arm["arrival"])))
    return results


def geometry_comparisons(rows):
    comparisons = []
    for key, a in rows.items():
        visit, shape, visible, observer = key
        contrasts = []
        if shape == 0:
            contrasts.extend((("taller_equal_words", (visit, 1, visible, observer)),
                              ("narrower_equal_rows", (visit, 2, visible, observer))))
        if not visible:
            contrasts.append(("visible", (visit, shape, 1, observer)))
        if observer == "terminal":
            contrasts.append(("irq_minus_terminal", (visit, shape, visible, "irq")))
        for axis, other in contrasts:
            b = rows.get(other)
            if b is None:
                continue
            landed = [a.get("landed"), b.get("landed")]
            dwell = (difference(b["dwell"], a["dwell"])
                     if landed[0] == landed[1] and "dwell" in a and "dwell" in b else None)
            comparisons.append(dict(key=key, axis=axis, launch_overlap=match(a, b),
                                    arrival=difference(b["arrival"], a["arrival"]), dwell=dwell, landed=landed))
    return comparisons


def mode_comparisons(rows):
    compared = []
    for mode in MODES:
        subset = {(key[0], *key[2:]): row for key, row in rows.items() if key[1] == mode}
        for contrast in geometry_comparisons(subset):
            compared.append(dict(contrast, other_modes=mode))
    for key, a in rows.items():
        visit, mode, shape, visible, observer = key
        if mode != MODES[0]:
            continue
        b = rows.get((visit, MODES[1], shape, visible, observer))
        if b is None:
            continue
        if any(a[name] != b[name] for name in ("commands", "texture", "depth", "end")):
            raise ValueError(f"Unmatched draw input at {key}")
        landed = [a.get("landed"), b.get("landed")]
        dwell = (difference(b["dwell"], a["dwell"])
                 if landed[0] == landed[1] and "dwell" in a and "dwell" in b else None)
        compared.append(dict(key=(visit, shape, visible, observer), axis="alternate_mode",
                             other_modes=list(MODES), launch_overlap=match(a, b),
                             arrival=difference(b["arrival"], a["arrival"]), dwell=dwell, landed=landed))
    return compared


def length_comparisons(rows):
    compared = []
    for key, a in rows.items():
        visit, shape, draws, visible, observer = key
        contrasts = [("more_draws", (visit, shape, count, visible, observer))
                     for count in LENGTH_DRAWS if count > draws]
        if shape == 0:
            contrasts.append(("tapered", (visit, 1, draws, visible, observer)))
        if not visible:
            contrasts.append(("visible", (visit, shape, draws, 1, observer)))
        if observer == "terminal":
            contrasts.append(("irq_minus_terminal", (visit, shape, draws, visible, "irq")))
        for axis, other in contrasts:
            b = rows.get(other)
            if b is None:
                continue
            landed = [a.get("landed"), b.get("landed")]
            same_cursor = (a["enter"]["value"] == b["enter"]["value"]
                           if observer in ("first_group_draw", "second_group_draw") else None)
            dwell = (difference(b["dwell"], a["dwell"])
                     if same_cursor and "dwell" in a and "dwell" in b else None)
            compared.append(dict(key=key, other=other, axis=axis, launch_overlap=match(a, b),
                                 arrival=difference(b["arrival"], a["arrival"]), dwell=dwell,
                                 same_cursor=same_cursor, landed=landed))
    return compared


def alignment_comparisons(rows):
    compared = []
    for key, a in rows.items():
        visit, shape, shift, observer = key
        others = [(visit, shape, later, observer) for later in ALIGNMENT_SHIFTS if later > shift]
        if observer == "terminal":
            others.append((visit, shape, shift, "irq"))
        for other in others:
            b = rows.get(other)
            if b is None:
                continue
            if any(a[k] != b[k] for k in ("unshifted_commands", "pixels", "covered_rows",
                                         "draws", "depth", "texture", "end")):
                raise ValueError(f"Unmatched color-alignment inputs at {key}")
            landed = [a.get("landed"), b.get("landed")]
            same_cursor = (a["enter"]["value"] == b["enter"]["value"]
                           if observer in ("first_group_draw", "second_group_draw") else None)
            dwell = (difference(b["dwell"], a["dwell"])
                     if same_cursor and "dwell" in a and "dwell" in b else None)
            compared.append(dict(key=key, other=other, launch_overlap=match(a, b), landed=landed,
                                 same_cursor=same_cursor, arrival=difference(b["arrival"], a["arrival"]),
                                 dwell=dwell, full_words=b["full_words"] - a["full_words"],
                                 partial_words=b["partial_words"] - a["partial_words"]))
    return compared


def origin_comparisons(rows):
    compared = []
    for key, base in rows.items():
        visit, shape, shift, origin, observer = key
        if shift or origin:
            continue
        origin_only = rows.get((visit, shape, 0, 8, observer))
        screen_only = rows.get((visit, shape, 4, 0, observer))
        both = rows.get((visit, shape, 4, 8, observer))
        if any(r is None for r in (origin_only, screen_only, both)):
            continue
        quartet = (base, origin_only, screen_only, both)
        for field in ("unshifted_color", "unshifted_commands", "pixels", "covered_rows", "draws",
                      "full_words", "partial_words", "depth", "texture", "end"):
            if any(r[field] != base[field] for r in quartet):
                raise ValueError(f"Unmatched color-origin input {field} at {key}")
        if (origin_only["painted"] != screen_only["painted"] or origin_only["color"] != screen_only["color"] or
                base["painted"][0] + 8 != origin_only["painted"][0] or
                origin_only["painted"][0] + 8 != both["painted"][0] or
                base["commands"] != origin_only["commands"] or screen_only["commands"] != both["commands"]):
            raise ValueError(f"Aliased or mismatched color origin at {key}")
        lo = max(r["launch_age"][0] for r in quartet)
        hi = min(r["launch_age"][1] for r in quartet)
        launch = [lo, hi] if lo <= hi and all(match(base, r) for r in quartet) else None
        a, b, c, d = (r["arrival"] for r in quartet)
        compared.append(dict(key=(visit, shape, observer), launch_overlap=launch,
                             arms=[(r["shift"], r["origin_bytes"]) for r in quartet],
                             arrivals=[a, b, c, d], landed=[r.get("landed") for r in quartet],
                             painted=[r["painted"] for r in quartet],
                             origin_delta=[difference(b, a), difference(d, c)],
                             screen_delta=[difference(c, a), difference(d, b)],
                             same_destination=difference(c, b),
                             interaction=difference(difference(d, c), difference(b, a))))
    return compared


def cadence_aperture(*rows):
    if not all(row and "arrival" in row for row in rows):
        return None
    if any(not any(row["below"]["count"]) or
           delta(row["below"]["count"][0], row["offer"][1]) <= 0 for row in rows):
        return None
    if any(not match(rows[0], row) for row in rows[1:]):
        return None
    lo = max(row["launch_age"][0] for row in rows)
    hi = min(row["launch_age"][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def cadence_comparisons(rows):
    compared = []
    partial = ("first_group_draw", "second_group_draw")
    cuts = (*partial, "terminal", "irq")
    for visit in (0, 1):
        for shape in range(len(LENGTH_SHAPES)):
            for offset_index, offset in enumerate(CADENCE_OFFSETS[1:], 1):
                previous = CADENCE_OFFSETS[offset_index - 1]
                for origin in dict.fromkeys((0, previous)):
                    pairs = {cut: (rows.get((visit, shape, origin, cut)), rows.get((visit, shape, offset, cut)))
                             for cut in cuts}
                    arrivals, cumulative = {}, []
                    for cut, (a, b) in pairs.items():
                        if a is None or b is None:
                            continue
                        if any(a[k] != b[k] for k in ("commands", "unshifted_color", "pixel", "pixels", "depth",
                                                      "texture", "covered_rows", "full_words", "partial_words", "end")):
                            raise ValueError(f"Unmatched origin-sweep inputs at {(visit, shape, origin, offset, cut)}")
                        if [p + offset - origin for p in a["painted"]] != b["painted"]:
                            raise ValueError(f"Untranslated output at {(visit, shape, origin, offset, cut)}")
                        phase = cadence_aperture(a, b)
                        same = a["enter"]["value"] == b["enter"]["value"] if cut in partial else None
                        arrivals[cut] = dict(launch_overlap=phase, same_cursor=same,
                                             landed=[a.get("landed"), b.get("landed")],
                                             arrival=difference(b["arrival"], a["arrival"]) if phase else None)
                    for index, cut in enumerate(partial):
                        for later in cuts[index + 1:]:
                            a, b = arrivals.get(cut), arrivals.get(later)
                            if not a or not b or not a["same_cursor"] or b["same_cursor"] is False:
                                continue
                            phase = cadence_aperture(*pairs[cut], *pairs[later])
                            if phase:
                                cumulative.append(dict(start=cut, end=later, launch_overlap=phase,
                                                       signed=difference(b["arrival"], a["arrival"])))
                    compared.append(dict(visit=visit, shape=shape, origin=origin, offset=offset,
                                         holdout=offset == CADENCE_HOLDOUT, cuts=arrivals, cumulative=cumulative))
    return compared


def direction_comparisons(rows):
    compared = []
    for visit in (0, 1):
        for shape, controls in enumerate(DIRECTION_CONTROLS):
            for origin, shifted in controls:
                for cut in DIRECTION_CUTS:
                    quartet = [rows.get((visit, mode, shape, offset, cut))
                               for mode in DIRECTION_MODES for offset in (origin, shifted)]
                    if not all(quartet):
                        continue
                    read_base, read_shift, off_base, off_shift = quartet
                    for a, b in ((read_base, read_shift), (off_base, off_shift)):
                        fixed = ("commands", "texture", "depth", "end")
                        if a["image_read"]:
                            fixed += ("unshifted_color", "pixel")
                        if any(a[k] != b[k] for k in fixed):
                            raise ValueError(f"Unmatched image-read pair at {(visit, shape, origin, shifted, cut)}")
                        if [p + shifted - origin for p in a["painted"]] != b["painted"]:
                            raise ValueError(f"Untranslated image-read pair at {(visit, shape, origin, shifted, cut)}")
                    if any(len({r[k] for r in quartet}) != 1 for k in (
                            "commands", "texture", "depth", "end", "pixels", "covered_rows", "full_words", "partial_words")):
                        raise ValueError(f"Changed geometry or inputs across image-read modes at {(visit, shape, cut)}")
                    phase = cadence_aperture(*quartet)
                    same_cursor = len({r["enter"]["value"] for r in quartet}) == 1 if cut in PARTIAL_CUTS else None
                    within_mode = [
                        (cadence_aperture(a, b), cut not in PARTIAL_CUTS or a["enter"]["value"] == b["enter"]["value"])
                        for a, b in ((read_base, read_shift), (off_base, off_shift))
                    ]
                    with_read, without_read = [
                        difference(b["arrival"], a["arrival"]) if overlap is not None and same else None
                        for (a, b), (overlap, same) in zip(((read_base, read_shift), (off_base, off_shift)),
                                                          within_mode, strict=True)
                    ]
                    valid = phase is not None and same_cursor is not False
                    compared.append(dict(visit=visit, shape=shape, origin=origin, shifted=shifted, cut=cut,
                                         launch_overlap=phase, same_cursor=same_cursor, within_mode=within_mode,
                                         landed=[r.get("landed") for r in quartet],
                                         arrivals=[r.get("arrival") for r in quartet],
                                         read_on=with_read, read_off=without_read,
                                         off_minus_on=difference(without_read, with_read) if valid else None))
    return compared


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require completion and functional guards")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["compared"] = comparisons(data)
    if data["magic"] in ("R0E7", "R0E8"):
        data["holdout_origin_bytes"] = CADENCE_HOLDOUT
    print(json.dumps(data, indent=2))
    return int(args.check and (data["complete"] != data["total"] or data["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
