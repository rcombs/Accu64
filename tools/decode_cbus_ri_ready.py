#!/usr/bin/env python3
"""Decode CRB1, CGR1 and DRT1 register and SP/RDP progress witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

ID = 4124
RETRY_ID = 4132
TAIL_ID = 4134
LINK_ID = 4135
HALT_ID = 4140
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
RETRY_LENGTHS = (0, 1536) + (4096,) * 10
LINK_LENGTHS = (0, 140 * 8, 141 * 8, 149 * 8, 150 * 8, 4096)
TAIL_LENGTHS = tuple(8 * (140 + qwords) for qwords in (0, 1, 2, 5, 9, 10, 11)) + (4096,) * 6
HALT_LENGTHS = (0, 4096, 30 * 8, 31 * 8, 40 * 8)


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated CRB1 header")
    h = dict(zip(KEYS, HEADER.unpack_from(raw), strict=True))
    halt = h["magic"] == b"SHD1"
    retry = h["magic"] in (b"CGR1", b"DRT1", b"DLK1") or halt
    tail = h["magic"] == b"DRT1"
    link = h["magic"] == b"DLK1"
    test_id = HALT_ID if halt else LINK_ID if link else TAIL_ID if tail else RETRY_ID if retry else ID
    last_profile = 6 if halt else 12 if link or tail else 20 if retry else 2 if h["version"] >= 3 else 7
    if (h["magic"] not in (b"CRB1", b"CGR1", b"DRT1", b"DLK1", b"SHD1") or h["version"] not in OWNER_LENGTHS or h["stride"] != ROW.size
            or retry and h["version"] != 3
            or h["count"] > h["expected"] or h["profile"] > last_profile
            or len(raw) != HEADER.size + h["expected"] * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (test_id, h["profile"])):
        raise ValueError("invalid CRB1 header or mailbox")
    h["magic"] = h["magic"].decode()
    owners = HALT_LENGTHS if halt else LINK_LENGTHS if link else TAIL_LENGTHS if tail else RETRY_LENGTHS if retry else OWNER_LENGTHS[h["version"]]
    commands = (*GAPS, "sp-signal") if retry else GAPS
    taps = (*OBSERVERS, "signal") if retry else OBSERVERS
    if halt or link:
        commands = (*commands, "dmem-read")
        taps = (*taps, "dry", "before-current", "train-current", "train-break")
    if halt:
        commands = (*commands, "cause")
    rows = []
    for i, v in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        age, slot, half, owner, dma, command, observer, delay, owner_first, release_shift = v[:10]
        if h["flags"]:
            observed = h["expected"] - 1 - i if h["profile"] and not h["profile"] % 2 else i
            if observed >= h["count"]:
                continue
        t = v[10:42]
        if (owner >= len(owners) or dma > 1 or command >= len(commands)
                or observer >= len(taps) or half not in (-1, 0) or (tail and owner_first > 1)):
            raise ValueError(f"invalid CRB1 coordinate {i}")
        incoming, local, cpu = list(t[6:8]), list(t[8:10]), list(t[12:14])
        issue_half = delta(t[31], cpu[0]) - 1
        start = t[5]
        train = (link or halt) and taps[observer] in ("train-current", "train-break")
        if train:
            origins = ("cpu-end", "cpu-end-late-sp", "sp-end", "sp-end-early-sp")
            if delay >= len(origins):
                raise ValueError(f"invalid DLK1 train origin {i}")
        elif retry:
            if delay >= 8:
                raise ValueError(f"invalid CGR1 issue step {i}")
            wait_slots = 3 * (42 - 1) - 7 + delay
        else:
            delay = delay or 40  # Earlier scopes leave this packet byte zero.
            wait_slots = 3 * (delay - 1)
        out = dict(
            age=age, slot=slot, half=half, owner_bytes=owners[owner], dma=dma, command=commands[command],
            observer=taps[observer], delay=delay, open=list(t[3:6]), bank=list(t[:3]), owner=incoming,
            release=local, dummy=list(t[10:12]), cpu=cpu, cpu_value=t[14],
            marker=list(t[15:17]), retire=list(t[17:19]), terminal=list(t[19:23]),
            settled_probe=list(t[23:25]), settled_word=t[25], ri_end=t[26], prime=t[27],
            halves=list(t[28:32]),
        )
        if retry:
            out["owner_case"] = owner
            out["issue_step"] = delay
        if tail or link:
            out["owner_issue_cpu_clock"] = (
                None if train and delay >= 2 else 2 * delta(incoming[0], start) + 5 - owner_first
            )
            out["owner_first"] = bool(owner_first)
            out["release_shift"] = release_shift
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
        if train:
            out["train_origin"] = origins[delay]
            out["rsp_end_slot"] = (None, None, 16, 32)[delay]
            out["cause_since_release"] = [delta(stamp, local[0]) for stamp in t[15:17]]
            if halt:
                step = release_shift if release_shift < 128 else release_shift - 256
                release_half = delta(t[29], local[0]) - 1
                out["release_shift_clocks"] = step
                out["realized_release_shift_clocks"] = 2 * (delta(local[0], start) - 1160) + release_half - 1
                out["release_half"] = release_half
                if out["command"] == "cause":
                    out["cause_open_after_release"] = 2 * delta(cpu[0], local[0]) + issue_half - release_half
                    out["cause_pending"] = bool(t[14] & 0x400)
        elif t[16]:
            # The delay loop executes three additional instructions per
            # additional iteration. The
            # minimum is measured from the release bracket opening and
            # includes no SP start, command or interrupt-delivery cost.
            earliest = 4 * delta(local[0], start) + 3 * (h["rsp_offer"] // 4 + wait_slots)
            latest = 4 * delta(t[16], start) + 3
            if observer == 3:
                # A separate MTC0 publishes the marker one instruction
                # after the offer. IRQ propagation can only widen the gap.
                out["offer_master"] = [earliest, latest - 3]
            elif link and taps[observer] == "before-current":
                out["pre_offer_rsp_slots"] = slot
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
        good_result = timing == [1, 0, 0, 0] if h["version"] < 3 else kind == 8 and lo <= value <= hi
        if h["magic"] in ("CGR1", "DRT1", "DLK1", "SHD1") and timing == [1, 0, 0, 0]:
            good_result = True
        if args.check and (h["flags"] or len(rows) != h["expected"] or any(r["flags"] for r in rows)
                           or not mailbox or mailbox["status"] or not good_result):
            raise ValueError("CRB1 qualified scope did not pass")
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
