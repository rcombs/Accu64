#!/usr/bin/env python3
"""Decode CRB1’s phase-matched register and SP/RDP progress witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

ID = 4124
HEADER = Struct(">4s18I")
ROW = Struct(">HHb7B40I")
KEYS = (
    "magic", "version", "stride", "profile", "expected", "count", "flags", "origin", "code",
    "owner_pc", "release_pc", "cpu_pc", "rsp_offer", "rsp_tap", "vi_control", "vi_h_start", "vi_v_start",
    "ri", "elapsed",
)
GAPS = ("nop", "vi-read", "mi-read", "vi-write")
OBSERVERS = ("word", "busy", "cursor", "offer")
OWNER_LENGTHS = {1: (0, 1536, 1920), 2: (0, 1120, 1536), 3: (0, 1120, 1536)}


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated CRB1 header")
    h = dict(zip(KEYS, HEADER.unpack_from(raw), strict=True))
    if (h["magic"] != b"CRB1" or h["version"] not in OWNER_LENGTHS or h["stride"] != ROW.size
            or h["count"] > h["expected"] or h["profile"] > (2 if h["version"] >= 3 else 7)
            or len(raw) != HEADER.size + h["expected"] * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, h["profile"])):
        raise ValueError("invalid CRB1 header or mailbox")
    h["magic"] = "CRB1"
    owners = OWNER_LENGTHS[h["version"]]
    rows = []
    for i, v in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        age, slot, half, owner, dma, command, observer, delay, *_ = v[:10]
        if h["flags"]:
            observed = h["expected"] - 1 - i if h["profile"] and not h["profile"] % 2 else i
            if observed >= h["count"]:
                continue
        t = v[10:42]
        if (owner >= len(owners) or dma > 1 or command >= len(GAPS)
                or observer >= len(OBSERVERS) or half not in (-1, 0)):
            raise ValueError(f"invalid CRB1 coordinate {i}")
        incoming, local, cpu = list(t[6:8]), list(t[8:10]), list(t[12:14])
        issue_half = delta(t[31], cpu[0]) - 1
        start = t[5]
        delay = delay or 40  # Earlier scopes leave this packet byte zero.
        out = dict(
            age=age, slot=slot, half=half, owner_bytes=owners[owner], dma=dma, command=GAPS[command],
            observer=OBSERVERS[observer], delay=delay, open=list(t[3:6]), bank=list(t[:3]), owner=incoming,
            release=local, dummy=list(t[10:12]), cpu=cpu, cpu_value=t[14],
            marker=list(t[15:17]), retire=list(t[17:19]), terminal=list(t[19:23]),
            settled_probe=list(t[23:25]), settled_word=t[25], ri_end=t[26], prime=t[27],
            halves=list(t[28:32]),
        )
        out.update(zip(
            ("local", "sp_cursor", "sp_status", "dpc_end", "pending", "ack", "compare", "flags"),
            v[42:], strict=True,
        ))
        if issue_half in (0, 1):
            out["issue_cpu_clock"] = 2 * delta(cpu[0], start) + issue_half + 4
            out["dependent_close_cpu_clocks"] = [
                2 * delta(cpu[1], cpu[0]) - issue_half - 4,
                2 * delta(cpu[1], cpu[0]) - issue_half - 3,
            ]
        if t[16]:
            # The delay loop executes three additional instructions per
            # additional iteration. The
            # minimum is measured from the release bracket opening and
            # includes no SP start, command or interrupt-delivery cost.
            earliest = 4 * delta(local[0], start) + 3 * (h["rsp_offer"] // 4 + 3 * (delay - 1))
            latest = 4 * delta(t[16], start) + 3
            if observer == 3:
                # A separate MTC0 publishes the marker one instruction
                # after the offer. IRQ propagation can only widen the gap.
                out["offer_master"] = [earliest, latest - 3]
            else:
                # Four instructions through the jump delay slot, then
                # the selected runway and the two pre-tap slots.
                # The normal SP interrupt write follows the local
                # observer by five instructions.
                out["local_tap_master"] = ([earliest + 3 * (slot + 7), latest - 15]
                                           if h["version"] >= 2 else None)
        rows.append(out)
    return dict(header=h, rows=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = parse(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        h, rows, mailbox = (packet[k] for k in ("header", "rows", "mailbox"))
        timing = mailbox["result"] if mailbox else [0, 0, 0, 0]
        kind, value, lo, hi = timing
        good_result = (kind == 8 and lo <= value <= hi) if h["version"] >= 3 else timing == [1, 0, 0, 0]
        if args.check and (h["flags"] or len(rows) != h["expected"] or any(r["flags"] for r in rows)
                           or not mailbox or mailbox["status"] or not good_result):
            raise ValueError("CRB1 qualified scope did not pass")
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
