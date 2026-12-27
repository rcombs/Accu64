#!/usr/bin/env python3
"""Decode #1286 PWS1 and compare posted-store turns near two locked-window loads."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s43I")
ROW = Struct(">IIii36I")
ARMS = ("nop", "imem", "dmem", "after-imem", "after-dmem")
PHASES, GAPS = 6, 6
TOTAL = GAPS * len(ARMS) * PHASES
PROFILES = (5, 6)
MASK = 0xFFFFFFFF
BANKS = ((0x37EAB552, 0x79318F26, 0xC94A174E), (0xA9C54163, 0xD60259C8, 0x27B193DE))
MARK = 0x5A91D3C7


def half(taps):
    return ((taps[1] - taps[0]) & MASK) - 1


def valid(taps):
    return half(taps) in (0, 1) and ((taps[2] - taps[0]) & MASK) == 3


def between(a, i, b, j):
    return 2 * ((b[j] - a[i]) & MASK) + half(b) - half(a)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1286, 0, "PWS1"):
            raise ValueError("Expected a #1286 PWS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PWS1 header")
    magic, version, profile, count, flags, elapsed, code, first, store, slots, drain, *state = HEADER.unpack_from(data)
    if (magic != b"PWS1" or version not in (1, 2) or profile not in PROFILES or count > TOTAL
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect PWS1 layout or selector")
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, errors, clocks, contrast = raw[:4]
        if cell != (TOTAL - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected PWS1 cell {cell} at row {i}")
        gap, arm, phase = cell // (len(ARMS) * PHASES), ARMS[cell // PHASES % len(ARMS)], cell % PHASES
        pre, pre_mi, quiet = raw[10:13]
        anchor_open, anchor_close, anchor_value = raw[13:16], raw[16:19], raw[19]
        opening, closing = raw[20:23], raw[23:26]
        witness, _, first_nonzero, second_nonzero, post, post_mi, end = raw[26:33]
        line0, line1, ri_before, ri_start, ri_after, ri_end, odd = raw[33:]
        offset = between(anchor_close, 0, opening, 2)
        phase_ok = (all(valid(t) for t in (anchor_open, anchor_close, opening, closing))
                    and offset == 1152 + phase and odd == phase % 2
                    and ((anchor_open[2] - quiet) & MASK) >= 8192
                    and ((anchor_close[0] - anchor_open[2]) & MASK) <= 2048
                    and ((closing[0] - opening[2]) & MASK) <= 1024
                    and ((end - closing[2]) & MASK) <= 512 and between(opening, 2, closing, 0) == clocks)
        clear = (((line1 - line0) & MASK) <= 48 and ((ri_start - line1) & MASK) >= 256
                 and ((ri_end - line0) & MASK) <= 2979 - 128 and ((ri_end - closing[2]) & MASK) <= 128
                 and ri_before == ri_after and ri_before & 0x20000)
        rows.append(dict(cell=cell, gap=gap, arm=arm, phase=phase, offset=offset, half=half(opening),
                         phase_ok=bool(phase_ok), clear=bool(clear), clocks=clocks, guest_contrast=contrast,
                         flags=errors, banks=raw[4:10], witness=(first_nonzero, second_nonzero, witness),
                         anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=anchor_value,
                         opening=opening, closing=closing, line=(line0, line1), ri=(ri_before, ri_after),
                         ri_start=ri_start, ri_end=ri_end, elapsed_after_line=(ri_end - line0) & MASK,
                         quiet=quiet, end=end, si=(pre, post), mi=(pre_mi, post_mi)))
    baseline = {(r["gap"], r["phase"]): r["clocks"] for r in rows if r["arm"] == "nop" and r["phase_ok"]}
    for r in rows:
        key = (r["gap"], r["phase"])
        if r["phase_ok"] and key in baseline:
            r["contrast"] = r["clocks"] - baseline[key]
    return dict(version=version, profile=profile, count=count, flags=flags, elapsed=elapsed,
                code=code, first=first, store=store, slots=slots, drain=drain, window=state[:3],
                ram=state[3:5], before=state[5:13], after=state[13:21], original=state[21:27],
                restored=state[27:33], mailbox=mailbox, rows=rows)


def check(packet):
    if (packet["count"] != TOTAL or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        bad = [(r["cell"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"PWS1 selector {packet['profile']} flags {packet['flags']:#x}, failing cells {bad[:8]}")
    if (packet["window"] != [3093, 0, 0x03FF0000] or packet["before"] != packet["after"]
            or packet["ram"][0] != packet["ram"][1] or packet["original"] != packet["restored"]):
        raise ValueError("PWS1 device or scratch state changed")
    for r in packet["rows"]:
        words = [list(bank) for bank in BANKS]
        if r["arm"] != "nop":
            words[int(r["arm"].endswith("imem"))][1] = MARK
        if (r["flags"] or not r["phase_ok"] or not r["clear"] or any(r["witness"])
                or r["anchor_value"] != packet["ram"][0] or r["banks"] != tuple(words[0] + words[1])):
            raise ValueError(f"PWS1 cell {r['cell']} failed its fixture check")
        if packet["version"] == 2 and r["guest_contrast"] != r["contrast"]:
            raise ValueError(f"PWS1 cell {r['cell']} failed its timing contrast")


def outcomes(packet):
    return {r["cell"]: (r["clocks"], r["witness"], r["banks"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                                or any(p["count"] != TOTAL for p in packets)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("Reciprocal PWS1 outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
