#!/usr/bin/env python3
"""Decode the MRQ6 SP read admission, address-latch and publication samples."""

import argparse
from pathlib import Path
import json
from struct import Struct

from check_sp_medium_latch import FIELDS, HEADER, SECOND_WORDS, THIRD_WORDS, passing_result
from check_sp_medium_queue import signed
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

TEST_ID = 4142
EXTRA_FIELDS = ("source_case", "strobes", "second_bytes", "word", "beam_lo", "beam_hi",
                "bank_lo", "bank_hi", "line", "bank_before", "bank_after")
ROW = Struct(f">{len(FIELDS) + SECOND_WORDS + THIRD_WORDS + len(EXTRA_FIELDS)}I")
SITES = ("local", "second_offer_pc", "probe_pc", "cpu_pc", "cpu_read", "cpu_dpc", "command_start", "command_end")
SOURCES = ("minus-32", "minus-16", "minus-48", "same-page", "minus-32-longer")
STROBES = ("original", "early-mem", "early-dram")
TREATMENTS = ("two-only", "address-only", "third-offer")


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated MRQ6 header")
    magic, version, count, complete, flags, stride, *sites = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"MRQ6", 6, ROW.size) or complete > count
            or len(raw) != HEADER.size + count * stride
            or mailbox and (mailbox["id"] != TEST_ID or mailbox["parameter"] > 8)):
        raise ValueError("Invalid MRQ6 header")

    rows = []
    second_end = len(FIELDS) + SECOND_WORDS
    for fields in ROW.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(FIELDS, fields[:len(FIELDS)], strict=True))
        if not row["sequence"]:
            continue
        row.update(zip(EXTRA_FIELDS, fields[-len(EXTRA_FIELDS):], strict=True))
        row.update(second_words=fields[len(FIELDS):second_end], third_words=fields[second_end:-len(EXTRA_FIELDS)],
                   source_placement=SOURCES[row["source_case"]], write_placement=STROBES[row["strobes"]],
                   treatment=TREATMENTS[row["kind"]], release_age=signed(row["release_lo"], row["bank_hi"]),
                   marker_bracket=[signed(row["negative_lo"], row["release_hi"]),
                                   signed(row["tap_hi"], row["release_lo"])])
        rows.append(row)
    rows.sort(key=lambda row: row["sequence"])
    return dict(count=count, complete=complete, flags=flags, mailbox=mailbox,
                sites=dict(zip(SITES, sites, strict=True)), rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        if args.check and (packet["flags"] or packet["complete"] != packet["count"]
                           or len(packet["rows"]) != packet["complete"]
                           or any(r["flags"] or r["sequence"] != i for i, r in enumerate(packet["rows"], 1))
                           or packet["mailbox"] and
                           (packet["mailbox"]["status"] or not passing_result(packet["mailbox"]))):
            raise ValueError("MRQ6 guest verdict failed")
    except (OSError, IndexError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
