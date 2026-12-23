#!/usr/bin/env python3
"""Decode #33 parameter 5, matching writeback visits by physical phase."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">18I")
ROW = Struct(">56I")
LINES, PHASES, PLACES = 20, 6, 3
CONTROLS = (0, 0, 2, 4, 8)
SHAPES = tuple((width, gap) for width in (2, 4, 8) for gap in (1, 2, 4))
SPLIT_START = len(CONTROLS) + len(SHAPES)
ARMS = SPLIT_START + len(SHAPES) * PLACES * 2
CELLS = PHASES * ARMS
HEAD = ("magic version stride count expected flags elapsed origin reference worker issue read "
        "prime ordered primary displaced remote lines").split()
TRIAL = ("visit phase arm dirty target flags edge_lower edge_upper ri_before ri_after busy pre post "
         "backing prime value issue drain").split()


def shape(arm):
    if arm < len(CONTROLS):
        return CONTROLS[arm], 0, int(arm == 1), 0
    if arm < SPLIT_START:
        width, gap = SHAPES[arm - len(CONTROLS)]
        return width, gap, 1, 0
    group, variant = divmod(arm - SPLIT_START, PLACES * 2)
    width, gap = SHAPES[group]
    return width, gap, variant % 2, variant // 2


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (33, 5, 0):
            raise ValueError("not a #33 parameter 5 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated IWB1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["lines"], p["expected"]) != (
            0x49574231, 1, ROW.size, LINES, 2 * CELLS):
        raise ValueError("invalid IWB1 format")
    if p["count"] > p["expected"] or len(raw) != HEADER.size + ROW.size * p["count"]:
        raise ValueError("invalid IWB1 payload size")
    if p["displaced"] - p["primary"] != 0x4000 or p["remote"] - p["primary"] != 0x80000:
        raise ValueError("unexpected victim alias placement")
    p.update(mailbox=mailbox, rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, order = divmod(i, CELLS)
        cell = CELLS - 1 - order if visit else order
        phase, arm = divmod(cell, ARMS)
        width, gap, invalid, place = shape(arm)
        gap_control = len(CONTROLS) <= arm < SPLIT_START
        dirty = 0 if gap_control else 2 * width
        r = dict(zip(TRIAL, words[:18], strict=True))
        if ((r["visit"], r["phase"], r["arm"], r["dirty"], r["target"], words[27:31]) !=
                (visit, phase, arm, dirty, p["primary"], (width, gap, invalid, place))):
            raise ValueError(f"invalid IWB1 visit order or plan at row {i}")
        r.update(width=width, gap=gap, invalid=invalid, place=place, gap_control=gap_control, stamps=words[18:27],
                 tags=words[31:51], backing_hash=words[51:54], first_dirty_words=words[54:56])
        p["rows"].append(r)
    return p


def paired(packet):
    rows = {(r["visit"], r["phase"], r["arm"]): r for r in packet["rows"] if not r["flags"]}
    out = []
    for (visit, phase, arm), r in rows.items():
        width, gap, invalid, place = shape(arm)
        if arm <= 1:
            continue
        peers = [("extra_over_clean", 0)]
        if arm >= SPLIT_START:
            peers.append(("split_minus_dense", 2 + (width.bit_length() - 2)))
            if invalid:
                peers.append(("invalid_minus_clean_gap", arm - 1))
                idle_arm = len(CONTROLS) + (arm - SPLIT_START) // (PLACES * 2)
                quiet = rows.get((visit, phase, idle_arm))
                clean = rows.get((visit, phase, 0))
                filled_gap = rows.get((visit, phase, arm - 1))
                if quiet and clean and filled_gap:
                    out.append(dict(visit=visit, phase=phase, arm=arm, peer=arm - 1, idle_peer=idle_arm,
                                    contrast="invalid_gap_interaction",
                                    issue=r["issue"] - filled_gap["issue"] - quiet["issue"] + clean["issue"],
                                    drain=r["drain"] - filled_gap["drain"] - quiet["drain"] + clean["drain"]))
            if place:
                peers.append(("displaced_minus_same_page", arm - place * 2))
        for name, other in peers:
            base = rows.get((visit, phase, other))
            if base is not None:
                out.append(dict(visit=visit, phase=phase, arm=arm, peer=other, contrast=name,
                                issue=r["issue"] - base["issue"], drain=r["drain"] - base["drain"]))
    return out


def passing(p):
    if p["count"] != p["expected"] or p["flags"] or not p["reference"] or any(r["flags"] for r in p["rows"]):
        return False
    if p["mailbox"]:
        kind, value, low, high = p["mailbox"]["result"]
        return (kind == 1 and value == low == high) or (kind == 8 and low <= value <= high)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    pairs = paired(packet)
    print(f"IWB1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for name in sorted({r["contrast"] for r in pairs}):
        entries = [r for r in pairs if r["contrast"] == name]
        issue, drain = [r["issue"] for r in entries], [r["drain"] for r in entries]
        print(f"{name:26} {len(entries):3} pairs   issue {min(issue):+d}..{max(issue):+d}   "
              f"ordered suffix {min(drain):+d}..{max(drain):+d} CPU clocks")
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, comparisons=pairs), separators=(",", ":")) + "\n")
    return int(args.check and not passing(packet))


if __name__ == "__main__":
    raise SystemExit(main())
