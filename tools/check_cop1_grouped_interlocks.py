#!/usr/bin/env python3
"""Decode GCI1, ICT1 or CBS1 conversion timing and signed Count contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_ifetch_row13 import triple

HEADER = struct.Struct(">36I")
ROW = struct.Struct(">45I")
PACK = ("tight", "grouped", "tail", "load_to_mul", "mul_to_trunc", "trunc_to_mfc1", "mfc1_to_integer",
        "load_train", "mul_train", "trunc_train", "mfc1_train")
FAMILY = ("pack", "mul_to_trunc_pair", "trunc_to_mfc1_pair", "independent", "grouped", "preloaded_products", "boundary")
ARMS = tuple((0, schedule, even, 0) for even in range(2) for schedule in range(len(PACK))) + tuple(
    (family, gap, 0, dep) for family in range(1, 3) for dep in range(2) for gap in range(2))


CONVERSIONS = (1, 2, 3, 4, 5, 8)
BOUNDARIES = ("tail", "after_first", "after_second", "after_third")
ICT_ARMS = (tuple((3, 0, n, 0) for n in CONVERSIONS)
            + tuple((3, gap, 4, 0) for gap in range(1, 4))
            + tuple((family, gap, even, 0) for family in (4, 5) for even in range(2) for gap in range(4)))


SUBTRACTIONS = {
    0: "full", 1: "no_load", 2: "no_transfer", 4: "no_pack",
    6: "no_transfer_or_pack", 7: "conversions_only", 8: "swapped_first_pair",
}
CBS_ARMS = tuple((6, gap, 0, mask) for mask in SUBTRACTIONS for gap in range(2))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated conversion header")
    (magic, version, complete, flags, stride, arms, repeats, code, open_, body, close,
     input_, output, live, vi_h, vi_v, ai_before, ai_after, *devices) = HEADER.unpack_from(raw)
    packet_type = {0x47434931: "GCI1", 0x49435431: "ICT1", 0x43425331: "CBS1"}.get(magic)
    schedule_table = {"GCI1": ARMS, "ICT1": ICT_ARMS, "CBS1": CBS_ARMS}.get(packet_type)
    if not packet_type or (version, stride, arms, repeats) != (1, ROW.size, len(schedule_table), 64):
        raise ValueError("Invalid conversion header")
    if complete > 2 * arms or len(raw) != HEADER.size + complete * stride or (complete != 2 * arms and not flags):
        raise ValueError("Invalid conversion packet length")
    if (open_ - code, body - code, close - code, output - input_) != (0x178, 0x1a0, 0x234, 1024):
        raise ValueError("Invalid conversion instruction or data addresses")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, family, schedule, even, dep, failed, result_hash, tag_errors, data_errors = words[:9]
        group, cell = divmod(i, arms)
        if visit != group or (family, schedule, even, dep) != schedule_table[-1-cell if visit else cell] or failed & ~flags:
            raise ValueError(f"Invalid {packet_type} visit metadata in row {i}")
        start, end = words[9:12], words[12:15]
        count = (end[0] - start[-1]) & 0xffffffff
        pre, post = triple(*start, (3, 3)), triple(*end, (3, 3))
        cpu_clocks = None if pre is None or post is None else 2 * count + post - pre
        if packet_type in ("ICT1", "CBS1"):
            placement = BOUNDARIES[schedule]
        else:
            placement = PACK[schedule] if family == 0 else ("adjacent", "spaced")[schedule]
        row = dict(visit=visit, family=FAMILY[family], schedule=placement,
                   even=bool(even) if family != 3 else None, dependent=bool(dep),
                         flags=failed, result_hash=result_hash, tag_errors=tag_errors, data_errors=data_errors,
                         open=start, close=end, count=count, open_half=pre, close_half=post, cpu_clocks=cpu_clocks,
                         fcsr=words[15], result=words[16], converted=words[17], product=words[18],
                         end_input=words[19], end_output=words[20],
                         i_pre=words[21:29], i_post=words[29:37], d_pre=words[37:41], d_post=words[41:45])
        if packet_type == "ICT1":
            row["conversions"] = even if family == 3 else 4
        elif packet_type == "CBS1":
            row["dependent"] = False
            row["subtractions"] = dep
            row["variant"] = SUBTRACTIONS[dep]
        rows.append(row)
    return dict(packet=packet_type, sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, repeats=repeats,
                code=code, open_pc=open_, body_pc=body, close_pc=close, input=input_, output=output, live=live,
                vi_h=vi_h, vi_v=vi_v, ai_before=ai_before, ai_after=ai_after,
                devices_before=devices[:9], devices_after=devices[9:], rows=rows)


def difference(name, a, b, repeats):
    delta = a["count"] - b["count"]
    clocks = None if None in (a["cpu_clocks"], b["cpu_clocks"]) else a["cpu_clocks"] - b["cpu_clocks"]
    keys = ("visit", "family", "schedule", "even", "dependent")
    if "conversions" in a:
        keys += ("conversions",)
    if "variant" in a:
        keys += ("variant",)
    return {k: a[k] for k in keys} | dict(
        comparison=name, reference=b["schedule"], count=delta, cpu_clocks=clocks,
        clocks_per_iteration=None if clocks is None else clocks / repeats)


def throughput_contrasts(packet):
    repeats = packet["repeats"]
    index = {(r["visit"], r["family"], r["even"], r["conversions"], r["schedule"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, family, even, count, placement), row in index.items():
        if placement != "tail":
            if tail := index.get((visit, family, even, count, "tail")):
                yield difference("relocated_minus_tail", row, tail, repeats)
        elif family == "independent" and count != CONVERSIONS[0]:
            previous_count = CONVERSIONS[CONVERSIONS.index(count) - 1]
            if previous := index.get((visit, family, even, previous_count, placement)):
                yield difference("larger_minus_smaller_train", row, previous, repeats) | {"reference_count": previous_count}


def boundary_contrasts(packet):
    repeats = packet["repeats"]
    rows = {(r["visit"], r["variant"], r["schedule"]): r for r in packet["rows"] if not r["flags"]}
    gap = {}
    for (visit, variant, placement), after in rows.items():
        if placement != "after_first":
            continue
        if tail := rows.get((visit, variant, "tail")):
            pair = difference("gap_minus_tail", after, tail, repeats)
            gap[visit, variant] = pair
            yield pair
    for (visit, variant), pair in gap.items():
        if variant == "full":
            continue
        reference = {"no_transfer_or_pack": "no_pack", "conversions_only": "no_transfer_or_pack"}.get(variant, "full")
        if full := gap.get((visit, reference)):
            delta = None if None in (pair["cpu_clocks"], full["cpu_clocks"]) else pair["cpu_clocks"] - full["cpu_clocks"]
            yield pair | dict(comparison="boundary_interaction", reference=reference,
                              count=pair["count"] - full["count"], cpu_clocks=delta,
                              clocks_per_iteration=None if delta is None else delta / repeats)


def contrasts(packet):
    if packet.get("packet") == "CBS1":
        yield from boundary_contrasts(packet)
        return
    if packet.get("packet") == "ICT1":
        yield from throughput_contrasts(packet)
        return
    index = {(r["visit"], r["family"], r["even"], r["dependent"], r["schedule"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, family, even, dep, schedule), row in index.items():
        group = visit, family, even, dep
        if family == "pack":
            base = (index.get(group + ("tight",)) if schedule == "grouped" else
                    index.get(group + ("tail",)) if schedule in PACK[3:] else None)
            if base:
                label = "grouped_minus_tight" if schedule == "grouped" else "relocated_minus_tail"
                yield difference(label, row, base, packet["repeats"])
            if even and (mixed := index.get((visit, family, False, dep, schedule))):
                yield difference("even_minus_mixed", row, mixed, packet["repeats"])
        else:
            if schedule == "adjacent" and (spaced := index.get(group + ("spaced",))):
                yield difference("adjacent_minus_spaced", row, spaced, packet["repeats"])
            if dep and (independent := index.get((visit, family, even, False, schedule))):
                yield difference("dependent_minus_independent", row, independent, packet["repeats"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data | {"contrasts": list(contrasts(data))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(data["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
