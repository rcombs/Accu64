#!/usr/bin/env python3
"""Decode GRR1 primer, backing and GRT1 dependent-return witnesses."""

import argparse
import json
from pathlib import Path
import struct

from decode_sp_gap_followup import GRT_KEYS, RECEIVERS
from decode_sp_post_interleaved import HEADER, HEADER_KEYS
from raw_text import unwrap
from scope_mailbox import decode

ROW = struct.Struct(">H4BH42I")
KEYS = GRT_KEYS + ("tag_before", "tag_after", "cached", "backing_0", "backing_1", "backing_2", "backing_3")
MODES = ("hit", "clean-other-page", "dirty-other-page", "remote")
PRIMERS = (0x1b0a10, 0x1b1210, 0x1b1210, 0x201a10)
LEADS = (65535, 6, 10, 11, 12, 24, 38, 39, 40, 41, 48, 224)


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated GRR1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"], header["id"]) != (
            b"GRR1", 1, ROW.size, 4115
    ) or not 0 <= header["profile"] <= 2:
        raise ValueError("unsupported GRR1 packet")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong GRR1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("GRR1 header disagrees with mailbox")
    header["magic"] = "GRR1"
    rows = []
    for values in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(KEYS, values, strict=True))
        mode = row.pop("accepted")
        if (mode >= len(MODES) or row["form"] >= len(RECEIVERS) or
                row["lead"] not in LEADS or max(row["phase"], row["requested_phase"]) >= 6):
            raise ValueError("invalid GRR1 visit identity")
        row["mode"] = MODES[mode]
        row["primer"] = PRIMERS[mode]
        row["receiver"] = RECEIVERS[row["form"]]
        rows.append(row)
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.capture.read_bytes())
        print(json.dumps({"header": header, "mailbox": mailbox, "rows": rows}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
