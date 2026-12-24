#!/usr/bin/env python3
"""Decode RSL1 resident stores around quiet PI, VI and MI loads."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


TEST = 2859
PHASES = 6
TARGETS = ("dry", "PI_STATUS", "VI_STATUS", "MI_VERSION")
PREDECESSORS = ("none", "adjacent", "one slot apart")
USES = ("independent", "dependent")
HEADER = Struct(">4s13I")
ROW = Struct(">36I")
HEAD_FIELDS = """magic version stride parameter count expected flags origin
                 load_pc elapsed vi_control h_start v_start ri_restored""".split()
ROW_FIELDS = """target predecessor use phase flags cycles load_slot_phase
                before after pi_before pi_after ri_before ri_after edge_lo edge_hi
                open0 open1 open close close1 close2 value tag_before tag_after
                store0 store1 pre_store consumer
                guard_lo0 guard_lo1 guard_lo2 guard_lo3 guard_hi0 guard_hi1 guard_hi2 guard_hi3""".split()


def delta(end, start):
    return (end - start) & 0xffffffff


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "RSL1"):
            raise ValueError("expected an RSL1 mailbox")
    if len(blob) < HEADER.size:
        raise ValueError("truncated RSL1 header")
    packet = dict(zip(HEAD_FIELDS, HEADER.unpack_from(blob), strict=True))
    order = [(target, pre, use, phase)
             for targets in (range(1), range(1, len(TARGETS)))
             for pre in range(len(PREDECESSORS)) for use in range(len(USES))
             for target in targets for phase in range(PHASES)]
    if packet["parameter"] == 2:
        order.reverse()
    if (packet["magic"] != b"RSL1" or packet["version"] != 1 or packet["stride"] != ROW.size
            or packet["parameter"] not in (0, 1, 2) or packet["count"] > packet["expected"]
            or packet["expected"] != len(order) or len(blob) != HEADER.size + packet["count"] * ROW.size
            or (mailbox is not None and mailbox["parameter"] != packet["parameter"])):
        raise ValueError("invalid RSL1 geometry")
    packet["magic"] = "RSL1"
    packet["mailbox"] = mailbox
    packet["rows"] = []
    for i, raw in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        if raw[:4] != order[i]:
            raise ValueError(f"invalid RSL1 visit order at row {i}")
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        row["open_half"] = delta(row["open1"], row["open0"]) - 1
        row["close_half"] = delta(row["close1"], row["close"]) - 1
        row["measured_open_phase"] = 2 * (delta(row["open"], packet["origin"]) % 3) + row["open_half"]
        packet["rows"].append(row)
    return packet


def contrasts(rows):
    cells = {(r["target"], r["predecessor"], r["use"], r["phase"]): r["cycles"]
             for r in rows if not r["flags"]}
    for (target, pre, use, phase), cycles in cells.items():
        no_store = cells.get((target, 0, use, phase))
        independent = cells.get((target, pre, 0, phase))
        dry = cells.get((0, pre, use, phase))
        successor = cells.get((target, 0, use, (phase + 1) % PHASES))
        if None not in (no_store, independent, dry, successor):
            yield dict(target=target, predecessor=pre, use=use, phase=phase,
                       store_minus_none=cycles - no_store, use_minus_independent=cycles - independent,
                       read_minus_dry=cycles - dry, store_minus_successor_phase=cycles - successor)


def summary(packet):
    print(f"{packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
          f"elapsed {packet['elapsed'] / 46875:.3f} ms")
    print("Target | Last store | Consumer | CPU clocks by verified opening phase")
    cells = {(r["target"], r["predecessor"], r["use"], r["phase"]): r["cycles"]
             for r in packet["rows"] if not r["flags"]}
    for target, name in enumerate(TARGETS):
        for pre, predecessor in enumerate(PREDECESSORS):
            for use, consumer in enumerate(USES):
                times = [str(cells.get((target, pre, use, phase), "-")) for phase in range(PHASES)]
                print(f"{name:<10} | {predecessor:<14} | {consumer:<11} | {' '.join(times)}")


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("packet", type=Path)
    args.add_argument("--json", type=Path)
    args.add_argument("--check", action="store_true")
    options = args.parse_args()
    packet = decode(options.packet.read_bytes())
    summary(packet)
    if options.json:
        packet["contrasts"] = list(contrasts(packet["rows"]))
        options.json.write_text(json.dumps(packet, indent=2) + "\n")
    if options.check:
        if packet["flags"] or packet["count"] != packet["expected"]:
            args.exit(1, "RSL1 fixture failed or returned an incomplete schedule\n")
        if packet["mailbox"]:
            kind, value, low, high = packet["mailbox"]["result"]
            if kind != 8 or not low <= value <= high:
                args.exit(1, "RSL1 guest timing verdict failed\n")
        for row in packet["rows"]:
            clocks = 2 * delta(row["close"], row["open"]) + row["close_half"] - row["open_half"]
            if (row["flags"] or row["cycles"] != clocks or row["phase"] != row["measured_open_phase"]
                    or row["load_slot_phase"] != (row["phase"] + 1) % PHASES):
                args.exit(1, "RSL1 recorded an invalid timing witness\n")


if __name__ == "__main__":
    main()
