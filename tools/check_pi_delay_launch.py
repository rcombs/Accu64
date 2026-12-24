#!/usr/bin/env python3
"""Decode the PDL1 delay-slot launch, target and held interrupt witnesses."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


ID = 2853
HEADER = Struct(">23I")
ROW = Struct(">40I2i")
VIDEOS = ("stopped", "blank-enabled")
TARGETS = (24, 0)
MODES = ("no-store", "hot", "cold")
CELLS = tuple(product(range(len(VIDEOS)), range(len(TARGETS)), range(6), range(len(MODES))))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated PDL1 header")
    keys = ("magic version id parameter count flags origin elapsed runner opening branch slot "
            "target_line poll source dest bytes final_pi final_mask lat pulse page release").split()
    packet = dict(zip(keys, HEADER.unpack_from(data)))
    if (packet["magic"], packet["version"], packet["id"]) != (0x50444c31, 1, ID):
        raise ValueError("unexpected PDL1 identity")
    argument = packet["parameter"]
    count = packet["count"]
    if argument not in (0, 1) or count > 2 * len(CELLS) or len(data) != HEADER.size + count * ROW.size:
        raise ValueError("invalid PDL1 packet size or parameter")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, argument, 0):
        raise ValueError("unexpected PDL1 mailbox selection")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, video, target, phase, mode, flags, clocks, before, after, bank, lower, upper = words[30:]
        order, cell = divmod(i, len(CELLS))
        order ^= argument
        if order:
            cell = len(CELLS) - 1 - cell
        if visit != order or (video, target, phase, mode) != CELLS[cell]:
            raise ValueError(f"unexpected PDL1 visit {i}")
        rows.append(dict(visit=visit, video=VIDEOS[video], target_offset=TARGETS[target], phase=phase,
                         mode=MODES[mode], flags=flags, clocks=clocks, stamps=words[:6],
                         clear=words[6:8], terminal=words[8:10], edge=words[10:12], gate=words[12],
                         ri=words[13:15], tags=words[15:17], cause=words[17:19], mi=words[19], pi=words[20],
                         acknowledged=words[21:24], primes=words[24:26], clear_samples=words[26], done=words[27],
                         cursor=words[28:30], vi=[before, after], bank_status=bank,
                         completion=[lower, upper] if mode else None))
    return dict(packet, mailbox=mailbox, rows=rows)


def pairs(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            key = tuple(row[k] for k in ("visit", "video", "target_offset", "phase"))
            groups[key][row["mode"]] = row
    for key, arms in sorted(groups.items()):
        if all(arm in arms for arm in MODES):
            hot, cold = arms["hot"], arms["cold"]
            h_lo, h_hi = hot["completion"]
            c_lo, c_hi = cold["completion"]
            yield dict(zip(("visit", "video", "target_offset", "phase"), key),
                       no_store=arms["no-store"]["clocks"], hot=hot["clocks"], cold=cold["clocks"],
                       target_delta=cold["clocks"] - hot["clocks"],
                       hot_completion=[h_lo, h_hi], cold_completion=[c_lo, c_hi],
                       completion_delta=[c_lo - h_hi, c_hi - h_lo])


def signed(value):
    return value - (1 << 32) if value & (1 << 31) else value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
        if args.check:
            if packet["flags"] or packet["count"] != 2 * len(CELLS) or any(r["flags"] for r in packet["rows"]):
                raise ValueError("incomplete or functional failure in PDL1 capture")
            if mailbox := packet["mailbox"]:
                kind, value, lower, upper = mailbox["result"]
                if kind != 8 or not signed(lower) <= signed(value) <= signed(upper):
                    raise ValueError(f"failing PDL1 guest result {mailbox['result']}")
        packet["pairs"] = list(pairs(packet))
        print(json.dumps(packet, indent=2))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
