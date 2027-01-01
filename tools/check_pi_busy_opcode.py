#!/usr/bin/env python3
"""Decode the PBA1 PI posted-write and read-only DMA crossover packets."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">19I")
ROWS = {1: Struct(">32I"), 2: Struct(">35I")}
DELAYS = (1, 8, 24, 48, 96, 160, 256, 384, 392, 408, 512)
ARMS = ("hot", "data", "opcode", "redirect")
COUNT_MASK = 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
    keys = ("magic version id profile expected complete stride flags origin cart dma_source dram "
            "saved_cart saved_dram lat pwd pgs rls elapsed").split()
    packet = dict(zip(keys, HEADER.unpack_from(raw), strict=True))
    profile, test_id = packet["profile"], packet["id"]
    layout = ROWS.get(packet["version"])
    # Retain the original scout's eight-cut raw packets.
    expanded = DELAYS if packet["expected"] > (384 if test_id == 4145 else 288) else (*DELAYS[:7], DELAYS[-1])
    compact = (1, 384, 392, 408) if test_id == 4145 else (1, 256, 408, 512)
    delays = expanded if profile else compact
    arms = (0, 1, 2, 3) if test_id == 4145 else (0, 1, 3)
    schedule = [(phase, delay, active) for phase in range(6) for delay in delays for active in range(2)]
    if profile == 2:
        schedule.reverse()
    if (packet["magic"] != 0x50424131 or not layout or test_id not in (4145, 4146)
            or profile not in (0, 1, 2) or packet["stride"] != layout.size
            or packet["expected"] != len(schedule) * len(arms) or packet["complete"] > packet["expected"]
            or len(raw) != HEADER.size + packet["complete"] * layout.size):
        raise ValueError("Invalid PBA1 packet")
    if mailbox is not None:
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (test_id, profile, 0):
            raise ValueError("Invalid PBA1 mailbox")
        packet["result"] = mailbox["result"]
    rows = []
    keys = ("arm active clocks flags settled settled_cursor settled_irq settle_lo settle_hi "
            "target offer phase delay origin source bank_lo bank_hi ri open0 open1 open2 jump "
            "close0 close1 close2 value status cursor irq sample_lo sample_hi done").split()
    if packet["version"] == 2:
        keys.extend(("guard_before", "guard_after", "wrong_words"))
    for index, words in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(keys, words, strict=True))
        cell, slot = divmod(index, len(arms))
        phase, delay, active = schedule[cell]
        if row["done"] and (row["phase"], row["delay"], row["active"], row["arm"]) != (phase, delay, active, arms[slot]):
            raise ValueError(f"Unexpected PBA1 visit {index}")
        row["arm"] = ARMS[row["arm"]]
        row["bank_age"] = (row["open2"] - row["bank_hi"]) & COUNT_MASK
        row["cursor_from_cart"] = row["cursor"] - packet["cart"]
        row["settled_from_cart"] = row["settled_cursor"] - packet["cart"]
        row["jumpto_close"] = (row["close0"] - row["jump"]) & COUNT_MASK
        row["open_to_jump"] = (row["jump"] - row["open2"]) & COUNT_MASK
        row["sample_from_open"] = [(row[stamp] - row["open2"]) & COUNT_MASK for stamp in ("sample_lo", "sample_hi")]
        rows.append(row)
    packet["rows"] = rows
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    print(json.dumps(packet, indent=2))
    expected = packet["expected"]
    verdict = [1, expected, expected, expected]
    return int(args.check and (packet["flags"] != 0 or packet["complete"] != expected
                               or packet.get("result", verdict) != verdict
                               or any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
