#!/usr/bin/env python3
"""Decode the integrated four-word cache refill stream and signed contrasts."""

import argparse
from functools import lru_cache
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

MASK = 0xffffffff
PRIME = 0x731acb92
BASE = 0x500000
CODE = 0x1a6c00
ENABLE = 0x20000
FUNCTIONAL_FLAGS = 0x1f
TIMING_FLAGS = {32: "resident", 64: "long", 128: "short", 256: "refresh", 512: "page_order",
                1024: "spacing"}
BANK = 0x10000
HEADER, ROW = Struct(">42I"), Struct(">22I")
SPACING_HEADER, SPACING_ROW = Struct(">2I"), Struct(">12I")
SLOTS = (0, 0, 24, 56, 104, 120, 128, 136, 184, 248)
PAGES = ("same_page", "next_page", "same_destination")
SPACING_ADDRESSES = ((0x7e0, 0x7f0), (0x7f0, 0x800), (0x810, 0x800))
SPACING_CASES = tuple(product(range(len(SLOTS)), range(len(PAGES)), range(4)))
DEVICES = "control h_start v_start h_sync leap sp dp dp_start dp_end dp_current ai_len ai_status pi si mi".split()
SHAPES = (
    ("long", 0x000, 65536, False, False),
    ("short", 0x400, 256, False, False),
    ("adjacent_ordered", 0x600, 64, False, False),
    ("adjacent_interleaved", 0x600, 64, True, False),
    ("remote_ordered", 0x600, 64, False, True),
    ("remote_interleaved", 0x600, 64, True, True),
)
CASES = tuple((shape, pause, hot, spaced)
              for shape in range(len(SHAPES)) for pause, hot, spaced in product(range(2), repeat=3)
              if shape or not pause)


def elapsed(end, start):
    return (end - start) & MASK


def quiet(d):
    return ((d["control"], d["h_start"], d["v_start"], d["h_sync"], d["leap"])
            == (0, 0, 0x03ff0000, 3093, 0x0c150c15)
            and d["sp"] & 0xd == 1 and not d["dp"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3)


@lru_cache
def expected(shape, hot):
    _, start, lines, interleave, remote = SHAPES[shape]
    footprint = 256 if shape == 0 and hot else lines
    digest = 0x811c9dc5
    for i in range(lines):
        index = i % footprint
        if interleave:
            index = (index >> 1) | ((index & 1) << 5)
        address = start + index * 16 + (0x2000 if remote and index & 32 else 0)
        for lane in range(4):
            last = 0xec53af27 ^ (((address // 4 + lane) * 0x9e3779b9) & MASK)
            digest = ((digest * 33) & MASK) ^ last
    return footprint, digest, last, BASE + address


def word_tag(offset):
    return 0xec53af27 ^ ((offset // 4 * 0x9e3779b9) & MASK)


def decode_spacing(raw, faults):
    completed, code = SPACING_HEADER.unpack_from(raw)
    if completed != 2 * len(SPACING_CASES) or not 0x80000 <= code < 0xc0000 or code % 32:
        faults.append(f"Spacing code or completion {code:#x}, {completed}/{2 * len(SPACING_CASES)}")
    rows = {}
    for i, w in enumerate(SPACING_ROW.iter_unpack(raw[SPACING_HEADER.size:])):
        visit, arm = divmod(i, len(SPACING_CASES))
        gap, page, hot = SPACING_CASES[arm]
        sequence, failure, ri0, ri1, start, returned, request, stop, first, second, slots, seed = w
        if not sequence:
            continue
        expected_sequence = arm + 1 if visit == 0 else 2 * len(SPACING_CASES) - arm
        first_offset, second_offset = SPACING_ADDRESSES[page]
        total = elapsed(stop, start)
        ages = (elapsed(returned, start), elapsed(request, returned), elapsed(stop, request)) if gap else None
        label = f"spacing {visit}/{gap}/{PAGES[page]}/{hot}"
        if (sequence, failure, first, second, slots, seed) != (
                expected_sequence, 0, word_tag(first_offset), word_tag(second_offset), SLOTS[gap],
                word_tag(0x2000) ^ word_tag(0x2800)):
            faults.append(f"{label}: sequence, work or tags")
        if not 0 < total < 1024:
            faults.append(f"{label}: outer Count bracket")
        if (gap and (not ages[0] or not ages[2] or sum(ages) != total
                     or not slots // 2 <= ages[1] <= slots // 2 + 16)
                or not gap and (returned or request)):
            faults.append(f"{label}: inner Count brackets")
        if not ri0 & ENABLE or not ri1 & ENABLE or (ri0 ^ ri1) & ~BANK:
            faults.append(f"{label}: refresh state")
        rows[visit, gap, page, hot] = dict(
            visit=visit, sequence=sequence, refresh="on", page=PAGES[page],
            slots=slots, observer="inner" if gap else "outer_only",
            first_hot=bool(hot & 1), next_hot=bool(hot & 2), failure=failure,
            addresses=[BASE + first_offset, BASE + second_offset], words=[first, second], prime=seed,
            count=[start, returned, request, stop] if gap else [start, stop],
            ticks=total, first_return=ages[0] if gap else None, return_to_request=ages[1] if gap else None,
            next_return=ages[2] if gap else None, refresh_words=[ri0, ri1])
    return code, rows


def spacing_comparisons(rows):
    if len(rows) != 2 * len(SPACING_CASES):
        return
    for visit, gap in product(range(2), range(len(SLOTS))):
        field = "next_return" if gap else "ticks"
        pages = []
        for page in range(len(PAGES)):
            both_cold, first_hot, next_hot, both_hot = [rows[visit, gap, page, hot] for hot in range(4)]
            continued = both_cold[field] - next_hot[field]
            control = first_hot[field] - both_hot[field]
            pages.append(dict(
                layout=PAGES[page], addresses=both_cold["addresses"],
                return_to_request=[s["return_to_request"] for s in (both_cold, first_hot, next_hot, both_hot)],
                first_return=[s["first_return"] for s in (both_cold, first_hot, next_hot, both_hot)],
                next_absolute=[s[field] for s in (both_cold, first_hot, next_hot, both_hot)],
                next_cold_minus_hot_after_cold=continued, next_cold_minus_hot_after_hot=control,
                cold_primary_interaction=continued - control))
        yield dict(visit=visit, slots=SLOTS[gap], refresh="on",
                   window="next_load" if gap else "both_loads", pages=pages,
                   cross_minus_same=pages[1]["next_cold_minus_hot_after_cold"] -
                   pages[0]["next_cold_minus_hot_after_cold"],
                   cross_minus_same_destination=pages[1]["next_cold_minus_hot_after_cold"] -
                   pages[2]["next_cold_minus_hot_after_cold"])


def decode(raw):
    count = 2 * len(CASES)
    stream_end = HEADER.size + count * ROW.size
    spacing_bytes = SPACING_HEADER.size + 2 * len(SPACING_CASES) * SPACING_ROW.size
    if len(raw) not in (stream_end, stream_end + spacing_bytes) or raw[:4] != b"RFS1":
        raise ValueError("Unexpected refill stream packet size or magic")
    _, version, ready, failed, complete, tv, mem, base, code, low, high, prime, *devices = HEADER.unpack_from(raw)
    before, after = (dict(zip(DEVICES, devices[i:i + len(DEVICES)], strict=True)) for i in (0, len(DEVICES)))
    faults = []
    if tv not in (0, 1, 2):
        faults.append(f"Unknown TV type {tv}")
    valid_versions = (1,) if len(raw) == stream_end else (2, 3)
    if version not in valid_versions or (ready, failed & FUNCTIONAL_FLAGS, complete, mem, base, code, low,
                                         high, prime) != (1, 0, count, 0x800000, BASE, CODE, 0, 0, PRIME):
        faults.append(f"Guest verdict {failed:#x}, {complete}/{count} arms, setup or guards")
    if not quiet(before) or not quiet(after) or any(before[k] != after[k] for k in ("dp_start", "dp_end", "dp_current")):
        faults.append("Device state")
    rows = {}
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:stream_end])):
        visit, index = divmod(i, len(CASES))
        shape, pause, hot, spaced = CASES[index]
        sequence = index + 1 if visit == 0 else 2 * len(CASES) - index
        name, offset, lines, _, _ = SHAPES[shape]
        (seq, actual_shape, actual_pause, actual_hot, actual_spaced, base, distinct, work, recovered, fault,
         start, stop, digest, last, address, count_work, seed, opened, closed, ri0, ri1, ri2) = w
        if not seq:
            continue
        footprint, want_digest, want_last, terminal = expected(shape, hot)
        scope = elapsed(closed, opened)
        duration = elapsed(stop, start)
        if (seq, actual_shape, actual_pause, actual_hot, actual_spaced, base, distinct, work) != (
                sequence, shape, pause, hot, spaced, BASE + offset, footprint, lines):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: schedule or addressing")
        if (digest, last, address, count_work, seed) != (want_digest, want_last, 0x80000000 | terminal, lines, PRIME):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: signature, prime or last address")
        if (not ri0 & ENABLE or not ri2 & ENABLE or bool(ri1 & ENABLE) == bool(pause)
                or (ri0 ^ ri2) & ~BANK or (ri0 ^ ri1) & ~(BANK | ENABLE)
                or pause and (scope >= 24000 or recovered < 2109375)
                or not pause and recovered):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: refresh state or recovery")
        live_edge = version == 3 and tv == 1 and shape and not pause
        min_age, max_age = (1152, 1280) if live_edge else (94, 1024)
        if live_edge and not (ri0 ^ ri1) & BANK:
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: refresh edge")
        if not (0 < duration < 8000000 and min_age <= elapsed(start, opened) < max_age
                and elapsed(closed, stop) < 1024):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: timing brackets")
        rows[visit, shape, pause, hot, spaced] = dict(
            visit=visit, shape=name, refresh="off" if pause else "on", cache="hot" if hot else "cold",
            consumer="spaced" if spaced else "immediate", sequence=seq, fault=fault, footprint=distinct,
            lines=lines, address=base, last_address=address, signature=digest, last_word=last, prime=seed,
            count=[start, stop], ticks=duration, gate=[opened, closed], gate_ticks=scope, recovery=recovered,
            refresh_words=[ri0, ri1, ri2])
    spacing_code, spacing = decode_spacing(raw[stream_end:], faults) if len(raw) > stream_end else (None, {})
    return dict(sha256=sha256(raw).hexdigest(), version=version, rows=rows, spacing=spacing, spacing_code=spacing_code,
                before=before, after=after, faults=faults,
                memory=mem, region=tv, base=BASE, code=CODE, guards=[low, high], verdict=failed,
                refill_timing_reference="ntsc" if tv == 1 else None,
                timing_failures=[label for bit, label in TIMING_FLAGS.items() if failed & bit])


def comparisons(rows):
    def cost(visit, shape, pause, spaced):
        return rows[visit, shape, pause, 0, spaced]["ticks"] - rows[visit, shape, pause, 1, spaced]["ticks"]

    for visit, shape, pause in product(range(2), range(len(SHAPES)), range(2)):
        if not shape and pause:
            continue
        a, b = [cost(visit, shape, pause, spaced) for spaced in (0, 1)]
        yield dict(kind="refill", visit=visit, shape=SHAPES[shape][0], refresh="off" if pause else "on",
                   cold_minus_hot=[a, b], immediate_minus_spaced_refill=a - b, immediate_minus_spaced=[
                       rows[visit, shape, pause, hot, 0]["ticks"] - rows[visit, shape, pause, hot, 1]["ticks"]
                       for hot in (0, 1)])
        if pause:
            yield dict(kind="refresh", visit=visit, shape=SHAPES[shape][0], off_minus_on_refill=[
                a - cost(visit, shape, 0, 0), b - cost(visit, shape, 0, 1)])
    for visit, pause in product(range(2), repeat=2):
        adjacent, remote = (
            [cost(visit, shape + 1, pause, s) - cost(visit, shape, pause, s) for s in (0, 1)]
            for shape in (2, 4)
        )
        yield dict(kind="page_order", visit=visit, refresh="off" if pause else "on",
                   adjacent_interleaved_minus_ordered=adjacent, remote_interleaved_minus_ordered=remote,
                   remote_minus_adjacent=[r - a for a, r in zip(adjacent, remote, strict=True)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        rows = report.pop("rows")
        report["rows"] = list(rows.values())
        spacing = report.pop("spacing")
        if spacing:
            report["spacing"] = list(spacing.values())
            report["spacing_contrasts"] = list(spacing_comparisons(spacing))
        if len(rows) == 2 * len(CASES):
            report["contrasts"] = list(comparisons(rows))
            report["references"] = []
            for path in args.reference:
                reference = decode(path.read_bytes())
                other = reference["rows"]
                if len(other) != len(rows):
                    raise ValueError(f"Incomplete reference {path}")
                report["references"].append(dict(sha256=reference["sha256"],
                    signed=[dict(key=key, count=r["ticks"] - other[key]["ticks"]) for key, r in rows.items()]))
                if spacing and reference["spacing"].keys() == spacing.keys():
                    fields = ("ticks", "first_return", "return_to_request", "next_return")
                    comparison = report["references"][-1]
                    comparison["spacing_signed"] = [dict(key=key, **{
                        field: r[field] - reference["spacing"][key][field] for field in fields if r[field] is not None
                    }) for key, r in spacing.items()]
        print(json.dumps(report, indent=2))
        if report["faults"]:
            parser.exit(1, "\n".join(report["faults"][:12]) + "\n")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
