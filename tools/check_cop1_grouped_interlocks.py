#!/usr/bin/env python3
"""Decode GCI1, ICT1, CBS1 and COV1 conversion timing and signed Count contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_ifetch_row13 import triple
from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">36I")
ROW = struct.Struct(">45I")
COV_ROW = struct.Struct(">54I")
PACK = ("tight", "grouped", "tail", "load_to_mul", "mul_to_trunc", "trunc_to_mfc1", "mfc1_to_integer",
        "load_train", "mul_train", "trunc_train", "mfc1_train")
FAMILY = ("pack", "mul_to_trunc_pair", "trunc_to_mfc1_pair", "independent", "grouped", "preloaded_products", "boundary", "operands")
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
COV_VARIANTS = (
    "original", "data_swap", "sources_swap", "sources_swap_operands_fixed",
    "destinations_swap", "destinations_and_data_swap", "original_first_pair_swap", "both_swaps_operands_fixed",
    "exact_positive", "inexact_positive", "exact_negative", "inexact_negative", "two_active_lanes",
    "f0_then_f2", "f4_then_f2", "f2_then_f0",
)
COV_TWO_LANES = COV_VARIANTS.index("two_active_lanes")
COV_DESTINATIONS = ((0, 1), (0, 2), (4, 2), (2, 0))
COV_ARMS = tuple((7, gap, 2 if variant >= COV_TWO_LANES else 4, variant)
                 for variant in range(len(COV_VARIANTS)) for gap in range(2))


def operand_schedule(variant):
    def pair_swap(values, enabled):
        return [values[1], values[0], *values[2:]] if enabled else list(values)

    uniform = [2.0, 2.5, -2.0, -2.5]
    values = [-1.5625, 2.5, 229376.0, -462848.0]
    lanes = list(range(4))
    if variant < 8:
        values = pair_swap(values, variant & 1)
        sources = pair_swap(lanes, variant & 2)
        destinations = pair_swap(lanes, variant & 4)
    else:
        if variant < COV_TWO_LANES:
            values = [uniform[variant - 8]] * 4
        sources, destinations = list(lanes), list(lanes)
    if variant >= COV_TWO_LANES:
        sources = sources[:2]
        destinations = list(COV_DESTINATIONS[variant - COV_TWO_LANES])

    results = list(range(0x24791aa0, 0x24791aa5))
    for src, dst in zip(sources, destinations, strict=True):
        results[dst] = int(values[src]) & 0xffffffff
    words = [struct.unpack(">I", struct.pack(">f", value))[0] for value in values]
    return dict(source_words=words, destination_words=results,
                source_registers=[8 + src for src in sources], destination_registers=destinations,
                operands=[values[src] for src in sources])



def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated conversion header")
    (magic, version, complete, flags, stride, arms, repeats, code, open_, body, close,
     input_, output, live, vi_h, vi_v, ai_before, ai_after, *devices) = HEADER.unpack_from(raw)
    packet_type = {0x47434931: "GCI1", 0x49435431: "ICT1", 0x43425331: "CBS1", 0x434f5631: "COV1"}.get(magic)
    schedule_table = {"GCI1": ARMS, "ICT1": ICT_ARMS, "CBS1": CBS_ARMS, "COV1": COV_ARMS}.get(packet_type)
    row_type = COV_ROW if packet_type == "COV1" else ROW
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (797, 0, packet_type):
        raise ValueError("Invalid conversion mailbox")
    if packet_type == "COV1" and mailbox and mailbox["parameter"] != 14:
        raise ValueError("Expected #797 COV1 parameter")
    if not packet_type or (version, stride, arms, repeats) != (1, row_type.size, len(schedule_table), 64):
        raise ValueError("Invalid conversion header")
    if complete > 2 * arms or len(raw) != HEADER.size + complete * stride or (complete != 2 * arms and not flags):
        raise ValueError("Invalid conversion packet length")
    if (open_ - code, body - code, close - code, output - input_) != (0x178, 0x1a0, 0x234, 1024):
        raise ValueError("Invalid conversion instruction or data addresses")
    rows = []
    for i, words in enumerate(row_type.iter_unpack(raw[HEADER.size:])):
        visit, family, schedule, even, dep, failed, result_hash, tag_errors, data_errors = words[:9]
        group, cell = divmod(i, arms)
        if visit != group or (family, schedule, even, dep) != schedule_table[-1-cell if visit else cell] or failed & ~flags:
            raise ValueError(f"Invalid {packet_type} visit metadata in row {i}")
        start, end = words[9:12], words[12:15]
        count = (end[0] - start[-1]) & 0xffffffff
        pre, post = triple(*start, (3, 3)), triple(*end, (3, 3))
        cpu_clocks = None if pre is None or post is None else 2 * count + post - pre
        if packet_type in ("ICT1", "CBS1", "COV1"):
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
        elif packet_type == "COV1":
            expected = operand_schedule(dep)
            row.update(variant=COV_VARIANTS[dep], conversions=even, even=None, dependent=False,
                       source_registers=expected["source_registers"], destination_registers=expected["destination_registers"],
                       operands=expected["operands"], source_words=list(words[45:49]),
                       destination_words=list(words[49:54]))
            if not failed and (row["source_words"] != expected["source_words"]
                               or row["destination_words"] != expected["destination_words"]
                               or tag_errors or data_errors):
                raise ValueError(f"Unexpected COV1 operands, results or guards at row {i}")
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


def operand_contrasts(packet):
    repeats = packet["repeats"]
    rows = {(r["visit"], r["variant"], r["schedule"]): r for r in packet["rows"] if not r["flags"]}
    gaps = {}
    for (visit, variant, placement), after in rows.items():
        if placement == "after_first" and (tail := rows.get((visit, variant, "tail"))):
            gaps[visit, variant] = pair = difference("gap_minus_tail", after, tail, repeats)
            yield pair
    for (visit, variant), pair in gaps.items():
        if variant == "original" or not (original := gaps.get((visit, "original"))):
            continue
        clocks = None if None in (pair["cpu_clocks"], original["cpu_clocks"]) else pair["cpu_clocks"] - original["cpu_clocks"]
        yield pair | dict(comparison="boundary_interaction", reference="original",
                          count=pair["count"] - original["count"], cpu_clocks=clocks,
                          clocks_per_iteration=None if clocks is None else clocks / repeats)


def contrasts(packet):
    if packet.get("packet") == "COV1":
        yield from operand_contrasts(packet)
        return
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
