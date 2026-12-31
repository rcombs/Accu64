#!/usr/bin/env python3
"""Decode the PDR1 PI refresh sweep without collapsing its offer brackets."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_train import HEADER_FIELDS, interval, subtract


MAGIC = 0x50445231
HEADER = Struct(">37I")
ROW = Struct(">27I")
BUFFER = 128
FULL_LENGTHS = 32
LADDER_AGES = {2: (4316, 4342), 3: (4288, 4348), 4: (4288, 4340), 5: (4288, 4344), 6: (4288, 4336)}
LADDER_CELLS = 2 * FULL_LENGTHS * 2
COMPACT_CELLS = 4
ROW_FIELDS = """
visit bytes flags delay length beam ri_old ri_new edge_lo edge_hi phase0 phase1 phase2 close clear pending
cause ri_after beam_after dram cart status mi ack mismatches guards hash
""".split()


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated PDR1 header")
    words = HEADER.unpack_from(data)
    fields = ["magic", "version", "stride", "expected", "complete", "flags", "order", "elapsed", *HEADER_FIELDS[8:]]
    header = dict(zip(fields, words[:19], strict=True))
    version = header["version"]
    if header["magic"] != MAGIC or (version != 1 and version not in LADDER_AGES) or header["stride"] != ROW.size:
        raise ValueError("invalid PDR1 header")
    if (header["order"] not in (0, 1) or header["complete"] > header["expected"]
            or len(data) != HEADER.size + header["complete"] * ROW.size):
        raise ValueError("invalid PDR1 size or order")
    header["domain"] = words[19:23]
    header["vi"] = words[23:37]
    ages = LADDER_AGES.get(version)
    ladder = ages is not None
    compact = ladder and header["expected"] == COMPACT_CELLS
    if ladder and (header["expected"] not in (COMPACT_CELLS, 2 * LADDER_CELLS)
                   or (compact and header["order"])):
        raise ValueError("invalid PDR1 ladder geometry")
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        if ladder:
            cells = COMPACT_CELLS if compact else LADDER_CELLS
            lengths = 2 if compact else FULL_LENGTHS
            visit, slot = divmod(i, cells)
            if visit ^ header["order"]:
                slot = cells - 1 - slot
            length = (slot // 2 % lengths + (FULL_LENGTHS - 1 if compact else 1)) * BUFFER
            age = ages[slot & 1]
            if (row["visit"], row["bytes"], row["delay"], row["length"]) != (visit, length, age, length - 1):
                raise ValueError(f"invalid PDR1 ladder arm {i}")
            row["window"] = "empty" if slot >= FULL_LENGTHS * 2 else "configured"
        elif row["visit"] > 1 or row["bytes"] not in (3968, 4096):
            raise ValueError("invalid PDR1 visit or length")
        row["cpu_half"] = (row["phase1"] - row["phase0"] - 1) & 0xffffffff
        row["offer_from_ri_edge"] = interval(row["phase2"], row["close"], row["edge_lo"], row["edge_hi"])
        row["raw_cause_from_offer"] = interval(row["clear"], row["pending"], row["phase2"], row["close"])
        rows.append(row)
    return dict(header=header, rows=rows)


def matching_opening(first, second):
    """Compare the RI edge-read apertures after subtracting each age."""
    if any(first[field] != second[field] for field in ("beam", "cpu_half", "ri_new")):
        return None
    a, b = first["delay"] // 2, second["delay"] // 2
    start, end = first["offer_from_ri_edge"]
    other_start, other_end = second["offer_from_ri_edge"]
    lo, hi = max(start - a, other_start - b), min(end - a, other_end - b)
    return [lo, hi] if lo <= hi else None


def ladder_differences(packet):
    ages = LADDER_AGES.get(packet["header"]["version"])
    if ages is None:
        return {}
    quiet_age, late_age = ages
    rows = {(r["visit"], r["window"], r["bytes"], r["delay"]): r
            for r in packet["rows"] if not r["flags"]}
    age_differences, increments, windows = [], [], []
    beams = defaultdict(lambda: defaultdict(list))
    for (visit, window, length, delay), row in sorted(rows.items()):
        beams[window, length, row["beam"]][delay].append(row)
        arrival = row["raw_cause_from_offer"]
        if delay == late_age and (quiet := rows.get((visit, window, length, quiet_age))):
            age_differences.append(dict(visit=visit, window=window, bytes=length, beam=row["beam"],
                                        opening=matching_opening(quiet, row),
                                        delta=subtract(arrival, quiet["raw_cause_from_offer"])))
        if previous := rows.get((visit, window, length - BUFFER, delay)):
            crossed = (packet["header"]["source"] + length - BUFFER) % 512 == 0
            increments.append(dict(visit=visit, window=window, bytes=length, delay=delay,
                                   page_crossing=crossed, opening=matching_opening(previous, row),
                                   delta=subtract(arrival, previous["raw_cause_from_offer"])))
        if window == "empty" and (configured := rows.get((visit, "configured", length, delay))):
            windows.append(dict(visit=visit, bytes=length, delay=delay, beam=row["beam"],
                                opening=matching_opening(configured, row),
                                delta=subtract(arrival, configured["raw_cause_from_offer"])))
    matched = []
    for (window, length, beam), by_age in sorted(beams.items()):
        for quiet, late in product(by_age[quiet_age], by_age[late_age]):
            opening = matching_opening(quiet, late)
            if opening is not None:
                matched.append(dict(window=window, bytes=length, beam=beam,
                                    visits=[quiet["visit"], late["visit"]], opening=opening,
                                    delta=subtract(late["raw_cause_from_offer"], quiet["raw_cause_from_offer"])))
    return dict(age_differences=age_differences, prefix_increments=increments,
                empty_minus_configured=windows, matched_age_differences=matched)


def compare(packet, reference):
    geometry = ("source", "dest", "domain", "vi")
    if any(packet["header"][field] != reference["header"][field] for field in geometry):
        raise ValueError("PDR1 comparison needs identical source, destination, PI domain and VI configuration")
    legacy = packet["header"]["version"] == reference["header"]["version"] == 1
    keys = ("visit", "bytes", "delay") if legacy else ("visit", "bytes", "delay", "window")
    rows = {tuple(r.get(k, "configured") for k in keys): r for r in reference["rows"] if not r["flags"]}
    output = []
    for row in packet["rows"]:
        key = tuple(row.get(k, "configured") for k in keys)
        other = rows.get(key)
        if row["flags"] or other is None:
            continue
        openings = [row["offer_from_ri_edge"], other["offer_from_ri_edge"]]
        common = [max(x[0] for x in openings), min(x[1] for x in openings)]
        if (row["beam"] != other["beam"] or row["cpu_half"] != other["cpu_half"]
                or row["ri_new"] != other["ri_new"] or common[1] < common[0]):
            continue
        output.append(dict(zip(keys, key, strict=True)) | dict(
            opening=common, delta=subtract(row["raw_cause_from_offer"], other["raw_cause_from_offer"])))
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet.update(ladder_differences(packet))
        if args.reference:
            packet["packet_minus_reference"] = compare(packet, decode(args.reference.read_bytes()))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(packet, indent=2))
    header = packet["header"]
    if args.check and (header["flags"] or header["complete"] != header["expected"]):
        parser.exit(1, f"PDR1 flags {header['flags']:#x}, completed {header['complete']}/{header['expected']}\n")


if __name__ == "__main__":
    main()
