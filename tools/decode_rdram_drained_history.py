#!/usr/bin/env python3
"""Decode DCH1 CPU command brackets and independent SP/PI witnesses."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rdram_three_crossover import HEADER, ROW_BYTES, decode as decode_rtx, elapsed, observation, stamp_span
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

INSERT = Struct(">3Bb15I")
COMMANDS = ("sham", "MI_VERSION", "VI_H_START", "RDRAM")


def sample(words, epoch):
    a, b, c, d, e, f, value = words
    open_half = elapsed(a, b) - 1
    close_half = elapsed(d, e) - 1
    return {
        "stamps": [a, b, c, d, e, f],
        "value": value,
        "clocks": 2 * elapsed(c, d) + close_half - open_half,
        "issue_half_cpu": 4 * elapsed(epoch, c) + 2 * open_half + 2,
        "closed_by_half_cpu": 4 * elapsed(epoch, d) + 2 * close_half + 2,
    }


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4129, "DCH1"):
            raise ValueError("Expected a #4129 DCH1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DCH1 header")
    words = list(HEADER.unpack_from(data))
    magic, version, stride, profile, planned, count = words[:6]
    if (magic, version, stride) != (b"DCH1", 1, ROW_BYTES + INSERT.size) or not 0 <= profile <= 8:
        raise ValueError("Unsupported DCH1 layout")
    if len(data) != HEADER.size + planned * stride or count > planned:
        raise ValueError("Incomplete DCH1 payload")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("DCH1 header and selector differ")
    reverse = profile != 0 and profile % 2 == 0
    core = [data[i:i + ROW_BYTES] for i in range(HEADER.size, len(data), stride)]
    # The DCH1 witness is the existing RTX1 structure, with the retired
    # dummy DPC stamp carrying the second insertion's opening.
    words[:4] = [b"RTX1", 1, ROW_BYTES, 7 if reverse else 6]
    packet = decode_rtx(HEADER.pack(*words) + b"".join(core))
    packet.update(profile=profile, mailbox=mailbox, magic="DCH1")
    groups = defaultdict(dict)
    for row in packet["rows"]:
        offset = HEADER.size + row["index"] * stride + ROW_BYTES
        command, commands, mode, pi_half, *stamps = INSERT.unpack_from(data, offset)
        if command >= len(COMMANDS) or commands not in (1, 2) or mode & ~3 or pi_half not in (-1, 0):
            raise ValueError("Bad DCH1 insertion identity")
        origin = row["opening"][2]
        row.update(command=COMMANDS[command], commands=commands, overlap=bool(mode & 1), pi_half=pi_half,
                   insertion_age=row["dp_age"], page_clocks=elapsed(*row["probe"]),
                   samples=[sample(stamps[:7], origin), sample(stamps[7:14], origin)],
                   drain_age=elapsed(origin, stamps[14]))
        close = row["samples"][1]["closed_by_half_cpu"]
        sp_offer = 4 * elapsed(origin, row["sp"][0]) + 3 * (packet["rsp_pcs"][0] // 4 + 39 * 3)
        row["sp_offer_margin_half_cpu"] = sp_offer - close
        if row["clients"] & 1:
            # PSB1's aligned 126-byte cursor and old destination word.
            # Keep the reference distinct from a RAM grant timestamp.
            row["pi_old_word_reference_margin_half_cpu"] = stamp_span(row, "pi")[0] + 2 * 2323 - close
        row["rise_age"] = [elapsed(row["bank"][1], origin), elapsed(row["bank"][0], origin)]
        if mode & 2:
            row["cart_progress_bytes"] = row["tap_word"] - packet["cart"]
        else:
            row["observed_publication"] = observation(packet, row)
        if row["observer"] == "dry":
            key = tuple(row[k] for k in ("swap", "pi_age", "pi_half", "clients", "command", "commands",
                                        "insertion_age", "cohort"))
            groups[key][row["target"]] = row["page_clocks"]
    packet["page_vectors"] = [dict(key=key, clocks=vector) for key, vector in sorted(groups.items())]
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = parse(args.capture.read_bytes())
        if args.check:
            if (packet["flags"] or not packet["planned"] or packet["count"] != packet["planned"]
                or any(row["flags"] for row in packet["rows"]) or not passing_result(packet["mailbox"])):
                raise ValueError(f"DCH1 guest grade failed with flags {packet['flags']:#x}")
        else:
            print(json.dumps(packet, indent=2))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
