#!/usr/bin/env python3
"""Decode fixed-placement HAL1 branch and load-use timing visits."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


TEST = 2863
PHASES = 6
ROUTES = ("straight", "untaken BNE", "untaken BNEL", "taken BNEL")
OBSERVERS = ("Count/Cause", "Count only", "outer only")
SHAPES = ("NOP", "NOP with gap", "scalar write", "LW dependent", "LW independent",
          "LW dependent with gap", "LW independent with gap")
HEADER = Struct(">4s17I")
ROW = Struct(">27I")
HEAD_FIELDS = """magic version stride parameter count flags origin entry branch slot closing
                 source elapsed busy_before busy_after vi_control h_start v_start""".split()
ROW_FIELDS = """route observer shape phase flags outer_clocks inner_clocks
                outer0 outer1 outer_open outer_close outer4 outer5
                near0 cause_before near_open near_close cause_after near5
                value independent prime d_before d_after i_branch i_open word""".split()


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "HAL1"):
            raise ValueError("expected a HAL1 mailbox")
    if len(blob) < HEADER.size:
        raise ValueError("truncated HAL1 header")
    packet = dict(zip(HEAD_FIELDS, HEADER.unpack_from(blob), strict=True))
    order = [(route, observer, shape, phase)
             for route in range(len(ROUTES)) for observer in range(len(OBSERVERS))
             for shape in range(len(SHAPES)) for phase in range(PHASES)]
    packet["expected"] = len(order)
    if packet["parameter"] == 2:
        order.reverse()
    if (packet["magic"] != b"HAL1" or packet["version"] != 1 or packet["stride"] != ROW.size
            or packet["parameter"] not in (0, 1, 2) or packet["count"] > len(order)
            or len(blob) != HEADER.size + packet["count"] * ROW.size
            or (mailbox is not None and mailbox["parameter"] != packet["parameter"])):
        raise ValueError("invalid HAL1 geometry")
    packet["magic"] = "HAL1"
    packet["mailbox"] = mailbox
    packet["rows"] = []
    for i, raw in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        if raw[:4] != order[i]:
            raise ValueError(f"invalid HAL1 visit order at row {i}")
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        row["outer_open_half"] = delta(row["outer1"], row["outer0"]) - 1
        row["outer_close_half"] = delta(row["outer4"], row["outer_close"]) - 1
        outer_phase = 2 * (delta(row["outer_open"], packet["origin"]) % 3) + row["outer_open_half"]
        row["nominal_near_phase"] = (outer_phase + 11) % PHASES
        if row["observer"] != 2:
            row["near_open_half"] = 2 - delta(row["near_open"], row["near0"])
            row["near_close_half"] = delta(row["near5"], row["near_close"]) - 1
            row["measured_near_phase"] = 2 * (delta(row["near_open"], packet["origin"]) % 3) + row["near_open_half"]
        packet["rows"].append(row)
    return packet


def contrasts(rows):
    cells = {(r["route"], r["observer"], r["shape"], r["phase"]): r for r in rows if not r["flags"]}
    for (route, observer, shape, phase), row in cells.items():
        matches = (
            ("straight", (0, observer, shape, phase)),
            ("dry", (route, observer, int(shape in (1, 5, 6)), phase)),
            ("outer only", (route, 2, shape, phase)),
            ("independent", (route, observer, {3: 4, 5: 6}.get(shape, shape), phase)),
        )
        for name, key in matches:
            other = cells.get(key)
            if other is None or other is row:
                continue
            result = dict(route=route, observer=observer, shape=shape, phase=phase, control=name,
                          outer_delta=row["outer_clocks"] - other["outer_clocks"])
            if row["inner_clocks"] and other["inner_clocks"]:
                result["inner_delta"] = row["inner_clocks"] - other["inner_clocks"]
            yield result


def summary(packet):
    print(f"{packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
          f"elapsed {packet['elapsed'] / 46875:.3f} ms")
    print("Route | Observer | Slot and consumer | Inner / outer CPU clocks by inner-opening phase")
    cells = {(r["route"], r["observer"], r["shape"], r["phase"]): r
             for r in packet["rows"] if not r["flags"]}
    for route, name in enumerate(ROUTES):
        for observer, meter in enumerate(OBSERVERS):
            for shape, variant in enumerate(SHAPES):
                rows = [cells.get((route, observer, shape, phase), {}) for phase in range(PHASES)]
                inner = " ".join(str(r.get("inner_clocks") or "-") for r in rows)
                outer = " ".join(str(r.get("outer_clocks", "-")) for r in rows)
                print(f"{name:<13} | {meter:<11} | {variant:<23} | {inner} / {outer}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    options = parser.parse_args()
    packet = decode(options.packet.read_bytes())
    summary(packet)
    if options.json:
        packet["contrasts"] = list(contrasts(packet["rows"]))
        options.json.write_text(json.dumps(packet, indent=2) + "\n")
    if options.check:
        if packet["flags"] or packet["count"] != packet["expected"]:
            parser.exit(1, "HAL1 fixture failed or returned an incomplete schedule\n")
        if packet["mailbox"]:
            kind, value, low, high = packet["mailbox"]["result"]
            if kind != 8 or not low <= value <= high:
                parser.exit(1, "HAL1 guest timing verdict failed\n")
        for row in packet["rows"]:
            outer = 2 * delta(row["outer_close"], row["outer_open"]) + row["outer_close_half"] - row["outer_open_half"]
            if row["flags"] or row["nominal_near_phase"] != row["phase"] or outer != row["outer_clocks"]:
                parser.exit(1, "HAL1 recorded an invalid enclosing timing witness\n")
            if row["observer"] != 2:
                inner = 2 * delta(row["near_close"], row["near_open"]) + row["near_close_half"] - row["near_open_half"]
                if row["measured_near_phase"] != row["phase"] or inner != row["inner_clocks"]:
                    parser.exit(1, "HAL1 recorded an invalid inner timing witness\n")


if __name__ == "__main__":
    main()
