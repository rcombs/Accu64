#!/usr/bin/env python3
"""Decode #559 PRD1 parser timing for RD64B and independent CPU LW visits."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">14I")
ROW = Struct(">70I")
SELECTORS = {0xe4: 48, 0xe8: 72}
MODES = ("RD64B control", "RD64B parse", "LW parse")


def valid_taps(taps):
    return half(taps) in (0, 1) and delta(taps[2], taps[0]) == 3


def relative(edge, start):
    return tuple(delta(tap, start) for tap in edge)


def transfer(values, opening):
    lower, upper, irq_lower, irq_upper, *state = values
    report = dict(busy_clear=(lower, upper), mi_si=(irq_lower, irq_upper),
                  first_state=state[:2], completion_state=state[2:])
    if upper and irq_upper and valid_taps(opening):
        report.update(offer_to_busy_clear=relative(report["busy_clear"], opening[0]),
                      offer_to_mi_si=relative(report["mi_si"], opening[0]))
    return report


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "PRD1")
                or mailbox["parameter"] not in SELECTORS):
            raise ValueError("Expected a #559 PRD1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PRD1 header")
    header = ("magic version stride expected complete flags elapsed source destination "
              "code wr_pc rd_pc lw_pc video")
    packet = dict(zip(header.split(), HEADER.unpack_from(raw), strict=True))
    expected, complete = packet["expected"], packet["complete"]
    if ((packet["magic"], packet["version"], packet["stride"]) != (0x50524431, 1, ROW.size)
            or expected not in SELECTORS.values() or complete > expected
            or len(raw) != HEADER.size + complete * ROW.size
            or (mailbox and expected != SELECTORS[mailbox["parameter"]])):
        raise ValueError("Invalid PRD1 layout or length")

    rows, schedule = [], []
    for index, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        age, pad, mode, skip, reverse, flags, fault = row[:7]
        case = age, pad, mode, skip
        if (mode >= len(MODES) or not 0 <= pad <= 25 or skip != 255 and not skip < pad
                or reverse != (index >= expected // 2)):
            raise ValueError(f"Invalid PRD1 visit at row {index}")
        if reverse and case != schedule[expected - 1 - index]:
            raise ValueError(f"Unexpected reciprocal visit at row {index}")
        schedule.append(case)
        w = row[14:54]
        reference, wr_offer, read_offer, lw_close = (w[i:i + 3] for i in (0, 4, 19, 34))
        wr, rd = transfer(w[7:15], wr_offer), transfer(w[22:30], read_offer)
        decoded = dict(age=age, pad=pad, mode=MODES[mode], skip=None if skip == 255 else skip,
                       reverse=bool(reverse), flags=flags, fault=fault, bank=row[7:9],
                       ri=row[9], initial_state=row[10:12], final_state=row[12:14],
                       reference=reference, guard=w[3], wr_offer=wr_offer, wr=wr, wr_ack=w[15:19],
                       read_offer=read_offer, rd=rd, rd_ack=w[30:34], lw_close=lw_close,
                       lw_value=w[37], dram=w[38], packet=row[54:])
        if all(valid_taps(taps) for taps in (reference, wr_offer, read_offer)):
            phase = clocks(reference, 0, wr_offer, 0)
            age_clocks = clocks(wr_offer, 0, read_offer, 0)
            decoded.update(reference_to_wr_clocks=phase, wr_to_read_clocks=age_clocks)
            if (phase, age_clocks) != (192, 2 * age) and not flags:
                raise ValueError(f"PRD1 timing differs from the gated phase at row {index}")
        if "offer_to_mi_si" in wr and valid_taps(read_offer):
            ready = tuple(max(i, q, key=lambda v: delta(v, wr_offer[0]))
                          for i, q in zip(wr["busy_clear"], wr["mi_si"], strict=True))
            decoded["wr_ready_to_offer"] = tuple(delta(read_offer[0], t) for t in reversed(ready))
        if "offer_to_mi_si" in rd:
            decoded.update(wr_to_rd_busy_clear=relative(rd["busy_clear"], wr_offer[0]),
                           wr_to_rd_mi_si=relative(rd["mi_si"], wr_offer[0]))
        if mode == 2 and valid_taps(lw_close) and valid_taps(read_offer):
            decoded.update(lw_clocks=clocks(read_offer, 2, lw_close, 0),
                           wr_to_lw_clocks=clocks(wr_offer, 0, lw_close, 0))
        rows.append(decoded)
    packet.update(mailbox=mailbox, rows=rows)
    return packet


def bounds(ivals):
    return f"{min(lo for lo, _ in ivals)}..{max(hi for _, hi in ivals)}"


def summarize(packet):
    print(f"PRD1 {packet['complete']}/{packet['expected']}, flags {packet['flags']:#x}; "
          "brackets in Count ticks, measured from the first tap before the offer")
    groups = defaultdict(list)
    for row in packet["rows"]:
        if row["flags"]:
            print(f"{row['mode']} pad {row['pad']}, age {row['age']}, reverse {row['reverse']}: "
                  f"flags {row['flags']:#x}, sampler fault {row['fault']}")
        if "wr_ready_to_offer" in row:
            groups[row["mode"], row["pad"], row["age"], row["skip"]].append(row)
    for (mode, pad, age, skip), rows in groups.items():
        result = f"{mode:13} pad {pad:2d} skip {str(skip):4} at {age:5d}"
        result += f"  WR ready to offer {bounds([r['wr_ready_to_offer'] for r in rows])}"
        if all("wr_to_rd_mi_si" in r for r in rows):
            busy = bounds([r["wr_to_rd_busy_clear"] for r in rows])
            irq = bounds([r["wr_to_rd_mi_si"] for r in rows])
            tail = bounds([r["rd"]["offer_to_mi_si"] for r in rows])
            result += f"  WR to RD busy {busy}, MI.SI {irq}; RD offer to MI.SI {tail}"
        if all("wr_to_lw_clocks" in r for r in rows):
            lo, hi = (f(r["wr_to_lw_clocks"] for r in rows) / 2 for f in (min, max))
            result += f"  WR to LW return {lo:g}..{hi:g}"
        print(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        summarize(packet)
    return int(args.check and (packet["flags"] or packet["complete"] != packet["expected"]
                              or (packet["mailbox"] and packet["mailbox"]["result"][1])))


if __name__ == "__main__":
    raise SystemExit(main())
