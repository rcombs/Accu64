#!/usr/bin/env python3
"""Decode the RBI1 resident-to-bridge load captures."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
else:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

TEST = 4005
PORTS = ("RI_REFRESH", "MI_VERSION", "VI_CURRENT", "open RDRAM")
ARMS = ("ALU/LW", "LW/LW", "LW/LW base", "LW/LW WAW", "LD/LW", "LW/LD", "LD/LD")
HEADER = Struct(">4s19I")
ROW = Struct(">12IQ10I7Q2I")
HEAD_FIELDS = """magic version stride parameter count flags origin entry bridge source
                 ri_initial ri_final vi_current mi_version busy_before busy_after elapsed
                 tag_lo tag_hi reserved""".split()
ROW_FIELDS = """port arm gap independent phase flags ri_before ri_after edge_lo edge_hi window
                resident_word expected use base origin turns epoch prime d_before d_after
                i_before i_after stamp0 stamp1 stamp2 stamp3 value pointer mismatch
                consumed final_base""".split()


def visit_order(parameter):
    pairs = list(product(range(len(PORTS)), range(4)))
    if parameter:
        pairs += [(3, arm) for arm in range(4, len(ARMS))]
    variants = (0, 1) if parameter else (0,)
    turns = (1, 2, 4) if parameter else (1,)
    order = [(port, arm, gap, independent, phase, n)
             for port, arm in pairs for gap, independent, n, phase in
             product(variants, variants, turns, range(6))]
    return order[::-1] if parameter == 2 else order


def unpack_turn(epoch, origin, packed):
    offsets = [(packed >> shift) & 0xffff for shift in (48, 32, 16, 0)]
    start, start_next, end, end_next = [(epoch + stamp) & 0xffffffff for stamp in offsets]
    open_half = offsets[1] - offsets[0] - 1
    close_half = offsets[3] - offsets[2] - 1
    opening = 2 * offsets[0] + open_half
    closing = 2 * offsets[2] + close_half
    phase = (2 * ((start - origin) & 0xffffffff) + open_half) % 6
    return dict(open_count=start, open_next=start_next, close_count=end, close_next=end_next,
                opening=opening, closing=closing, open_half=open_half, close_half=close_half,
                phase=phase, clocks=closing - opening)


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "RBI1"):
            raise ValueError("expected an RBI1 mailbox")
    if len(blob) < HEADER.size:
        raise ValueError("truncated RBI1 header")
    packet = dict(zip(HEAD_FIELDS, HEADER.unpack_from(blob), strict=True))
    order = visit_order(packet["parameter"])
    if (packet["magic"] != b"RBI1" or packet["version"] != 1 or packet["stride"] != ROW.size
            or packet["parameter"] not in (0, 1, 2) or packet["count"] > len(order)
            or len(blob) != HEADER.size + packet["count"] * ROW.size
            or (mailbox is not None and mailbox["parameter"] != packet["parameter"])):
        raise ValueError("invalid RBI1 geometry")
    packet.update(magic="RBI1", mailbox=mailbox, expected_rows=len(order), rows=[])
    for expected, raw in zip(order[:packet["count"]], ROW.iter_unpack(blob[HEADER.size:]), strict=True):
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        actual = tuple(row[key] for key in ("port", "arm", "gap", "independent", "phase", "turns"))
        if actual != expected:
            raise ValueError(f"invalid RBI1 visit {len(packet['rows'])}: {actual}, expected {expected}")
        row["port_name"], row["arm_name"] = PORTS[row["port"]], ARMS[row["arm"]]
        row["samples"] = []
        prior = None
        for i in range(row["turns"]):
            turn = unpack_turn(row["epoch"], row["origin"], row[f"stamp{i}"])
            turn["prior_phase"] = prior["phase"] if prior else None
            turn["transfer"] = turn["opening"] - prior["closing"] if prior else None
            turn["prior_slot_phase"] = (turn["phase"] + 5 - row["gap"]) % 6
            turn["bridge_slot_phase"] = turn["phase"]
            row["samples"].append(turn)
            prior = turn
        row["ring_clocks"] = prior["closing"] - row["samples"][0]["opening"]
        packet["rows"].append(row)
    return packet


def summarize(packet):
    print(f"{packet['count']}/{packet['expected_rows']} visits, flags {packet['flags']:#x}, "
          f"{packet['elapsed'] / 46875:.2f} ms")
    print("Port | Preceding/bridge operation | Spacer | Consumer | CPU clocks by opening phase 0–5")
    for port, arm, gap, independent in sorted({
            (r["port"], r["arm"], r["gap"], r["independent"]) for r in packet["rows"]}):
        cells = [set() for _ in range(6)]
        for row in packet["rows"]:
            if (row["port"], row["arm"], row["gap"], row["independent"]) != (port, arm, gap, independent):
                continue
            for turn in row["samples"]:
                cells[turn["phase"]].add(turn["clocks"])
        clocks = " ".join("/".join(map(str, sorted(cell))) or "-" for cell in cells)
        print(f"{PORTS[port]} | {ARMS[arm]} | {gap} | {'ALU' if independent else 'SRL'} | {clocks}")


def passed(packet):
    if (packet["count"] != packet["expected_rows"] or packet["flags"] or
            any(row["flags"] for row in packet["rows"])):
        return False
    if packet["mailbox"] is None:
        return True
    kind, observed, lower, upper = packet["mailbox"]["result"]
    return kind == 8 and observed == lower == upper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check and not passed(packet):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
