#!/usr/bin/env python3
"""Decode the PDR1 PI refresh sweep without collapsing its offer brackets."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_train import HEADER_FIELDS, interval, subtract


MAGIC = 0x50445231
HEADER = Struct(">37I")
ROW = Struct(">27I")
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
    if (header["magic"], header["version"], header["stride"]) != (MAGIC, 1, ROW.size):
        raise ValueError("invalid PDR1 header")
    if (header["order"] not in (0, 1) or header["complete"] > header["expected"]
            or len(data) != HEADER.size + header["complete"] * ROW.size):
        raise ValueError("invalid PDR1 size or order")
    header["domain"] = words[19:23]
    header["vi"] = words[23:37]
    rows = []
    for raw in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        if row["visit"] > 1 or row["bytes"] not in (3968, 4096):
            raise ValueError("invalid PDR1 visit or length")
        row["cpu_half"] = (row["phase1"] - row["phase0"] - 1) & 0xffffffff
        row["offer_from_ri_edge"] = interval(row["phase2"], row["close"], row["edge_lo"], row["edge_hi"])
        row["raw_cause_from_offer"] = interval(row["clear"], row["pending"], row["phase2"], row["close"])
        rows.append(row)
    return dict(header=header, rows=rows)


def compare(packet, reference):
    geometry = ("source", "dest", "domain", "vi")
    if any(packet["header"][field] != reference["header"][field] for field in geometry):
        raise ValueError("PDR1 comparison needs identical source, destination, PI domain and VI configuration")
    keys = ("visit", "bytes", "delay")
    rows = {tuple(r[k] for k in keys): r for r in reference["rows"] if not r["flags"]}
    output = []
    for row in packet["rows"]:
        key = tuple(row[k] for k in keys)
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
