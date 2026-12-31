#!/usr/bin/env python3
"""Decode AOW1's RSP BUSY history, marker and CPU post witnesses."""

import argparse
import json
from pathlib import Path
import struct

from decode_sp_post_survivor import ROW_KEYS
from raw_text import unwrap
from scope_mailbox import decode

HEADER = struct.Struct(">4s14I")
ROW = struct.Struct(">H4BH47I")
HEADER_KEYS = (
    "magic", "version", "stride", "id", "profile", "origin", "count", "expected",
    "flags", "elapsed", "local", "first_pc", "worker_words", "sample_pc", "initial_status",
)
ROW_FIELDS = ROW_KEYS + (
    "prime_low", "prime_high", "prime_word", "compare", "release_low", "release_high",
    "last_no_irq_low", "last_no_irq_high", "first_irq_low", "first_irq_high",
    "mi_before", "mi_final", "busy_0_31", "busy_32_63", "busy_at_report", "token",
)
MODES = ("parked", "dry", "observe")
PEERS = ("nop", "vi", "same", "conflict")
LEADS = (0xffff, 32, 38, 39, 40, 48, 56, 224)


def decode_visit(values, version):
    row = dict(zip(ROW_FIELDS, values, strict=True))
    row["reserved"] = row.pop("accepted")
    if version >= 2:
        row["post_status"] = row.pop("value")
    mode, case = divmod(row["form"], 2 * len(PEERS))
    with_posts, peer = divmod(case, len(PEERS))
    if (mode >= len(MODES) or row["lead"] not in LEADS
            or max(row["requested_phase"], row["phase"]) >= 6):
        raise ValueError("invalid AOW1 visit identity")
    row["mode"] = MODES[mode]
    row["posts"] = bool(with_posts)
    row["peer"] = PEERS[peer]
    if mode:
        history = (row["busy_0_31"] << 32) | row["busy_32_63"]
        busy = [slot for slot in range(64) if (history >> (63 - slot)) & 1]
        row["first_busy"] = busy[0] if busy else None
        row["last_busy"] = busy[-1] if busy else None
        row["busy_samples"] = len(busy)
    return row


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated AOW1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["stride"], header["id"]) != (
        b"AOW1", ROW.size, 4109
    ) or header["version"] not in (1, 2) or not 0 <= header["profile"] <= 2:
        raise ValueError("unsupported AOW1 format")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("wrong AOW1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (header["id"], header["profile"]):
        raise ValueError("AOW1 header disagrees with mailbox")
    header["magic"] = "AOW1"
    rows = [decode_visit(row, header["version"]) for row in ROW.iter_unpack(data[HEADER.size:])]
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
