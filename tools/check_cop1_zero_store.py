#!/usr/bin/env python3
"""Decode the Accu64 ZSU1 signed-zero COP1 timing capture."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s19I")
OPERAND = Struct(">4I")
ROW = Struct(">66I")
HEAD = """
magic version expected completed stride errors cases arms repeats
code open body close live vi_control vi_h vi_v busy initial_fcsr body_count
""".split()
OPS = ("empty", "store-only", "mul.s", "add.s")
MODES = ("dense", "immediate", "independent", "spaced")


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] not in (775, 1558) or mailbox["parameter"] or mailbox["status"]:
            raise ValueError("unexpected ZSU1 mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("truncated ZSU1 header")
    packet = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    arms, cases = packet["arms"], packet["cases"]
    if (packet["magic"], packet["version"], packet["stride"]) != (b"ZSU1", 1, ROW.size):
        raise ValueError("unsupported ZSU1 header")
    if cases < 4 or arms != 2 + (cases - 2) * len(MODES) or packet["expected"] != 4 * arms:
        raise ValueError("invalid ZSU1 plan dimensions")
    start = HEADER.size + cases * OPERAND.size
    completed = packet["completed"]
    if completed > packet["expected"] or len(raw) != start + completed * ROW.size:
        raise ValueError("invalid ZSU1 packet size")

    packet["magic"] = "ZSU1"
    operands = packet["operands"] = []
    for op, lhs, rhs, expected in OPERAND.iter_unpack(raw[HEADER.size:start]):
        if op >= len(OPS):
            raise ValueError("invalid ZSU1 operation")
        operands.append(dict(op=OPS[op], lhs=lhs, rhs=rhs, expected=expected))

    rows = packet["rows"] = []
    for index, values in enumerate(ROW.iter_unpack(raw[start:])):
        visit, half, operand, mode, errors, cycles = values[:6]
        order, slot = divmod(index, 2 * arms)
        if order:
            slot = 2 * arms - 1 - slot
        cell, phase = divmod(slot, 2)
        expected_operand = cell if cell < 2 else 2 + (cell - 2) // len(MODES)
        expected_mode = (0, 2)[cell] if cell < 2 else (cell - 2) % len(MODES)
        if (visit, half, operand, mode) != (order, phase, expected_operand, expected_mode):
            raise ValueError(f"unexpected ZSU1 visit at record {index}")
        s = values[6:]
        rows.append(dict(
            visit=visit, half=half, operand=operand, mode=MODES[mode], errors=errors, cycles=cycles,
            lead=s[:4], output=s[4:12], tail=s[12:16], expected=s[16], stamps=s[17:23],
            drain=s[23], fcsr=s[24], result=s[25:33], source=s[33:35],
            i_pre=s[35:44], i_post=s[44:53], d_pre=s[53:55], d_post=s[55:57],
        ))
    return packet


def check(packet):
    if packet["errors"] or packet["expected"] != packet["completed"]:
        failed = [(r["visit"], r["half"], r["operand"], r["mode"], r["errors"])
                  for r in packet["rows"] if r["errors"]]
        raise ValueError(f"ZSU1 {packet['completed']}/{packet['expected']}, "
                         f"fixture flags {packet['errors']:#x}, failed visits {failed}")


def intervals(row):
    return {
        "cpu_clocks": row["cycles"],
        "count": (row["stamps"][3] - row["stamps"][2]) & 0xFFFFFFFF,
        "closing_to_drained_count": (row["drain"] - row["stamps"][3]) & 0xFFFFFFFF,
    }


def analysis(packet):
    """Compare visits with the same realized Count half."""
    rows = {(r["visit"], r["half"], r["operand"], r["mode"]): r
            for r in packet["rows"] if not r["errors"]}
    finite = {}
    for i, op in enumerate(packet["operands"]):
        if op["op"] in ("mul.s", "add.s"):
            finite.setdefault(op["op"], i)
    report = {}
    for (visit, half, i, mode), row in rows.items():
        observed = intervals(row)
        summary = dict(observed)
        comparisons = {"minus_empty": (0, "dense")}
        if mode != "dense":
            comparisons["minus_store_only"] = (1, "independent")
        op = packet["operands"][i]["op"]
        if op in finite:
            comparisons["minus_finite"] = (finite[op], mode)
            if mode in ("immediate", "spaced"):
                comparisons["minus_independent"] = (i, "independent")
            if mode == "spaced":
                comparisons["minus_immediate"] = (i, "immediate")
        for label, (other, other_mode) in comparisons.items():
            peer = rows.get((visit, half, other, other_mode))
            if peer is not None:
                baseline = intervals(peer)
                summary[label] = {key: value - baseline[key] for key, value in observed.items()}
        report[f"{visit}/{half}/{i}/{mode}"] = summary
    return report


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--rows", action="store_true")
    args = cli.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    packet["analysis"] = analysis(packet)
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
