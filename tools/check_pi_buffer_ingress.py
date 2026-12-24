#!/usr/bin/env python3
"""Decode compensated PBI1 tail and same-launch first-buffer observations."""

import argparse
import json
from collections import defaultdict
from itertools import product
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import common
from check_pi_delivery_train import HEADER_FIELDS, interval, signed, subtract
from check_pi_read_admission import passing_result
from check_pi_third_origin_prefix import RI_FIELDS
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">43I")
ROWS = {1: Struct(">54I"), 2: Struct(">55I"), 3: Struct(">55I")}
TAILS = (8, 16, 32, 64, 96, 128)
FINE_BASE = 32
FINE_PADS = 40
LEADS = (0, 24, *((FINE_BASE,) * FINE_PADS), 60, 72, 120, 0, 36, 60, 72)
HELD = len(LEADS) - 4
ROW_FIELDS = """
bytes pad window held lead flags payload_errors guard_errors victim_errors data_hash
neutral_lo neutral_hi neutral_edge_lo neutral_edge_hi neutral_beam
setup_lo setup_hi setup_edge_lo setup_edge_hi setup_beam
origin_before vertical_before origin_after vertical_after edge_lo edge_hi stop complete
""".split()
TERMINAL_FIELDS = """
issue_lo issue_hi observed_lo observed_hi beam_before end_dram end_cart irq_pi
reg_errors cause eret resume
""".split()


def compensation(tail, domain):
    return (128 - tail) // 2 * (2 + domain[1] + domain[3]) * 3 // 4


def schedule(profile, domain, version):
    cells = []
    for tail, slot, window, arm in product(TAILS, range(len(LEADS)), range(2), range(2)):
        shift = 0 if slot in (0, HELD) else compensation(tail, domain)
        lead = 48 if version < 3 and slot == HELD + 2 else LEADS[slot]
        pad = 2 * (shift & 1)
        if 2 <= slot < 2 + FINE_PADS:
            pad += slot
        cells.append((tail, slot, window, arm, 128 + tail * arm, int(slot >= HELD),
                      lead + (shift & ~1), pad, shift))
    return cells if profile == 11 else list(reversed(cells))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated PBI1 header")
    h = HEADER.unpack_from(data)
    p = dict(zip(HEADER_FIELDS, h[:19], strict=True))
    profile = p["full"]
    domain = h[19:23]
    cells = schedule(profile, domain, p["version"])
    layout = ROWS.get(p["version"])
    if (p["magic"] != int.from_bytes(b"PBI1", "big") or layout is None or p["stride"] != layout.size
            or profile not in (11, 12) or p["expected"] != len(cells) or p["complete"] > p["expected"]
            or len(data) != HEADER.size + p["complete"] * layout.size
            or (mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2451, profile, 0))):
        raise ValueError("Incorrect PBI1 header or selection")

    rows = []
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        tail, slot, window, arm, length, held, lead, pad, shift = cells[i]
        row = dict(zip(ROW_FIELDS, w[:28], strict=True))
        row["lead"] = signed(row["lead"])
        if (row["bytes"], row["window"], row["held"], row["lead"], row["pad"]) != (length, window, held, lead, pad):
            raise ValueError(f"Unexpected PBI1 visit at row {i}")
        terminal = dict(zip(TERMINAL_FIELDS, w[42:54], strict=True))
        row.update(terminal, tail=tail, slot=slot, arm=arm, index=i, compensation=shift,
                   offset_cpu=2 * (lead - shift) + pad,
                   fall=dict(zip(RI_FIELDS, w[28:33], strict=True)),
                   rise=dict(zip(RI_FIELDS, w[33:38], strict=True)),
                   post=dict(zip(("lo", "hi", "word", "beam"), w[38:42], strict=True)))
        if row["complete"]:
            offer = row["issue_lo"], row["issue_hi"]
            observed = row["observed_lo"], row["observed_hi"]
            row["opening"] = interval(*offer, row["edge_lo"], row["edge_hi"])
            row["effective_opening"] = tuple(value - shift for value in row["opening"])
            row["bank_opening"] = interval(*offer, row["rise"]["lo"], row["rise"]["hi"])
            row["duration"] = interval(*observed, *offer)
            if p["version"] >= 2:
                row["compare_seen"] = w[54]
                row["poll_opening"] = interval(*offer, row["edge_lo"], w[54])
                row["effective_poll"] = tuple(value - shift for value in row["poll_opening"])
        rows.append(row)
    return p | dict(mailbox=mailbox, domain=domain, vi=h[23:37], grade=h[37:41],
                    origin=h[41], screen_hash=h[42], rows=rows)


def cohorts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["window"], row["tail"]][row["slot"], row["arm"]] = row
    return groups


def excess(group, slot, arm):
    base = HELD if slot >= HELD else 0
    earlier, later = (group.get((i, arm)) for i in (base, slot))
    if (earlier is None or later is None or earlier["flags"] or later["flags"]
            or "duration" not in earlier or "duration" not in later):
        return None
    return subtract(later["duration"], earlier["duration"])


def onset(group):
    clear, delayed = [], []
    for slot in range(2, 2 + FINE_PADS):
        row = group.get((slot, 1))
        cost = excess(group, slot, 1)
        if cost is None:
            continue
        if cost[1] <= 8:
            clear.append(row)
        if cost[0] >= 12:
            delayed.append(row)
    return clear, delayed


def timing_table(packet):
    print(f'2451/{packet["full"]}: {packet["complete"]}/{packet["expected"]} visits '
          f'flags {packet["flags"]:#x} grade {packet["grade"]}')
    print("Excess is relative to the same-length unshifted cut. Intervals use Count.")
    print("Fine offsets are programmed CPU clocks after nominal serial compensation.")
    print("The tight poll interval uses Count reads immediately before the negative and positive Cause samples.")
    for (window, tail), group in sorted(cohorts(packet).items()):
        rows = [(row, excess(group, slot, 1), excess(group, slot, 0))
                for (slot, arm), row in sorted(group.items()) if arm and "duration" in row]
        print(f"{('passing V', 'empty V')[window]} +{tail} bytes")
        for row, tail_cost, first_cost in rows:
            a, b = group.get((row["slot"], 0)), row
            same_phase = common((a["opening"], b["opening"])) if a and "opening" in a else None
            print(f' {"H" if row["held"] else "V"} {row["offset_cpu"]:>3} CPU  '
                  f'offer {str(row["effective_opening"]):>16}   duration {str(row["duration"]):>14}'
                  f'   excess {str(tail_cost):>12}   first {str(first_cost):>12}  '
                  f'matched {bool(same_phase)}')
        clear, delayed = onset(group)
        if clear and delayed:
            last, first = clear[-1], delayed[0]
            axis = "effective_poll" if packet["version"] >= 2 else "effective_opening"
            bracket = (max(row[axis][0] for row in clear), min(row[axis][1] for row in delayed))
            print(f'   latest programmed clear {last["offset_cpu"]} CPU {last[axis]}, '
                  f'first programmed delayed {first["offset_cpu"]} CPU {first[axis]}, '
                  f'admitted cutoff {bracket} Count')


def check(packet):
    if packet["complete"] != packet["expected"] or packet["flags"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError("PBI1 fixture failed")
    if not passing_result(packet["grade"]) or (
            packet["mailbox"] and packet["grade"] != tuple(packet["mailbox"]["result"])):
        raise ValueError("PBI1 guest verdict failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            timing_table(packet)
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
