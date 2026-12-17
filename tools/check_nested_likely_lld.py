#!/usr/bin/env python3
"""Decode the NLL1 nested BGTZ/BEQL LLD and exception-frame visits."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER_FIELDS = """
magic version count complete flags stride
code seed phase bypass bgtz beql slot
refill_0 refill_1 extended_0 extended_1 general_0 general_1 status epc mask mi
status_after epc_after mask_after mi_after elapsed
entryhi context xcontext
refill_after_0 refill_after_1 extended_after_0 extended_after_1 general_after_0 general_after_1
""".split()
ROW_FIELDS = "visit mode rt31 exl seed_bd level flags fault_pc".split()
FRAME_FIELDS = "epc bad cause status mi vector".split()
FINAL_FIELDS = "value backing guard path returned".split()
HEADER = Struct(">28I3Q6I")
ROW = Struct(">8I" + "2Q4I" * 3 + "3Q2I")
MODES = ("misaligned", "aligned", "nop", "annulled", "bypassed")
LEVELS = ("idle", "masked", "pending")
VISIT_ROWS = 8 * len(MODES) * len(LEVELS)
TEST_ID = 1591
MAGIC = 0x4E4C4C31


def decode(raw):
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        if (header["id"], header["parameter"], header["status"], header["raw_magic"]) != (TEST_ID, 0, 0, "NLL1"):
            raise ValueError("Expected a #1591 NLL1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Short NLL1 header")
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (packet["magic"], packet["version"], packet["count"], packet["stride"]) != (MAGIC, 1, 2 * VISIT_ROWS, ROW.size):
        raise ValueError("Unsupported NLL1 layout")
    if packet["complete"] > packet["count"] or len(raw) != HEADER.size + packet["complete"] * ROW.size:
        raise ValueError("NLL1 size disagrees with the completed row count")
    if (packet["bypass"] + 8, packet["bgtz"] + 4, packet["beql"] + 4) != (
            packet["bgtz"], packet["beql"], packet["slot"]):
        raise ValueError("NLL1 branch and slot addresses are inconsistent")
    rows = []
    for ordinal, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, index = divmod(ordinal, VISIT_ROWS)
        if visit:
            index = VISIT_ROWS - 1 - index
        index, mode = divmod(index, len(MODES))
        state, level = divmod(index, len(LEVELS))
        row = dict(zip(ROW_FIELDS, words[:8], strict=True))
        if words[:6] != (visit, mode, state >> 2, state & 1, (state >> 1) & 1, level):
            raise ValueError(f"Unexpected NLL1 arm at row {ordinal + 1}")
        row.update(mode=MODES[mode], level=LEVELS[level])
        for n, frame in enumerate(("seed", "pre", "post")):
            offset = 8 + len(FRAME_FIELDS) * n
            stamp = dict(zip(FRAME_FIELDS, words[offset:offset + len(FRAME_FIELDS)], strict=True))
            row[frame] = stamp | {
                "bd": stamp["cause"] >> 31, "exception": (stamp["cause"] >> 2) & 31,
                "ip2": (stamp["cause"] >> 10) & 1, "mi_sp": stamp["mi"] & 1,
            }
        row.update(zip(FINAL_FIELDS, words[-5:], strict=True))
        rows.append(row)
    return packet | {"magic": "NLL1", "sha256": sha256(raw).hexdigest(), "rows": rows}


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError(f"NLL1 completed {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a clean guest verdict.")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
