#!/usr/bin/env python3
"""Decode guarded SP DMA payloads and third-slot return cuts."""

import argparse
import json
from struct import Struct
from pathlib import Path

from check_pi_read_admission import passing_result
from decode_sp_gap_source import ROW as P2W_ROW
from decode_sp_post_interleaved import HEADER, HEADER_KEYS, ROW as GRT_ROW, ROW_KEYS
from decode_sp_post_witness import HEADER_KEYS as P2W_HEADER_KEYS, ROW_FIELDS
from raw_text import unwrap
from scope_mailbox import decode

OFFSETS = (152, 248, 24, 280, 320)
RECEIVERS = ("SP_STATUS", "MI_INTR", "VI_V_INTR")
NO_DMA = 65535
STT_SETTLED = 65534
MASK = 0xffffffff
GRT_KEYS = ROW_KEYS + ("prime_low", "prime_high", "prime_word", "compare")
GLB_ROW = Struct(GRT_ROW.format + "I")
GLB_KEYS = GRT_KEYS + ("length",)
GLB_GEOMETRIES = {
    NO_DMA: (392,), 6: (128, 136, 256, 320), 24: (256, 264, 320),
    48: (384, 392), 224: (392,),
}
STT_ROW = Struct(GLB_ROW.format + "I")
STT_KEYS = GLB_KEYS + ("offset",)
STT_GEOMETRIES = {
    (NO_DMA, 0): (384,),
    (6, 0): (64, 96, 120, 128), (24, 0): (192, 224, 248, 256),
    (48, 0): range(264, 385, 8),
    (48, 8): (264, 312, 320, 344, 376), (48, 64): (256, 264, 288, 320),
}


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated gap follow-up header")
    magic, version, stride, test_id, profile, *_ = HEADER.unpack_from(data)
    if magic == b"P2W1" and test_id == 4112 and 0 <= profile <= 6:
        format_row, keys, row_keys = P2W_ROW, P2W_HEADER_KEYS, ROW_FIELDS
    elif magic == b"GRT1" and test_id == 4113 and 0 <= profile <= 4:
        format_row, keys, row_keys = GRT_ROW, HEADER_KEYS, GRT_KEYS
    elif magic == b"GLB1" and test_id == 4116 and 0 <= profile <= 2:
        format_row, keys, row_keys = GLB_ROW, HEADER_KEYS, GLB_KEYS
    elif magic == b"STT1" and test_id == 4117 and 0 <= profile <= 2:
        format_row, keys, row_keys = STT_ROW, HEADER_KEYS, STT_KEYS
    else:
        raise ValueError("unsupported gap follow-up ID or profile")
    if (version != 1 and (magic != b"STT1" or version != 2)) or stride != format_row.size:
        raise ValueError("unsupported gap follow-up wire layout")
    header = dict(zip(keys, HEADER.unpack_from(data), strict=True))
    if len(data) != HEADER.size + header["count"] * stride:
        raise ValueError("wrong gap follow-up packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (test_id, profile):
        raise ValueError("packet and mailbox identifiers differ")
    header["magic"] = magic.decode("ascii")
    rows = []
    for record in format_row.iter_unpack(data[HEADER.size:]):
        row = dict(zip(row_keys, record[:len(row_keys)], strict=True))
        index = row.pop("accepted")
        if max(row["phase"], row["requested_phase"]) >= 6:
            raise ValueError("invalid opening phase")
        if magic == b"P2W1":
            if index >= len(OFFSETS) or row["form"] not in (0, 1) or (
                row["lead"] not in (NO_DMA, 224) and row["lead"] > 56
            ):
                raise ValueError("invalid packet-two visit identity")
            offset = OFFSETS[index]
            row["geometry"] = index
            row["offset"] = offset
            row["source_word"] = record[len(row_keys)]
            row["destination"] = record[len(row_keys) + 1:]
            row["sampled_word"] = row["destination"][2 + offset // 4] if offset < 320 else None
        else:
            control_leads = (NO_DMA, 224)
            if magic == b"STT1" and version == 2:
                control_leads = (NO_DMA, STT_SETTLED)
            if index >= 2 or row["form"] >= len(RECEIVERS) or (
                row["lead"] not in control_leads and row["lead"] > 60
            ):
                raise ValueError("invalid third-slot visit identity")
            if magic == b"GLB1" and (
                row["form"] == 0 or row["length"] not in GLB_GEOMETRIES.get(row["lead"], ())
            ):
                raise ValueError("invalid queued-successor visit identity")
            if magic == b"STT1":
                key = (row["lead"], row["offset"])
                lengths = (384,) if key == (control_leads[1], 0) else STT_GEOMETRIES.get(key, ())
                if row["form"] == 0 or row["length"] not in lengths:
                    raise ValueError("invalid short-packet visit identity")
            row["placement"] = index
            row["receiver"] = RECEIVERS[row["form"]]
        row["opening_after_offer"] = (row["open_high"] - row["offer_high"]) & MASK
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": mailbox, "rows": rows}, indent=2))
        if args.check and (header["flags"] or not rows or len(rows) != header["expected"]
                           or any(r["flags"] for r in rows) or not mailbox or not passing_result(mailbox)):
            raise ValueError("gap follow-up scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
