#!/usr/bin/env python3
"""Decode PRF1's settled first RD64B phase and observer sweep."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_si_parser_rd64 import HEADER, ROW, transfer, valid_taps
from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


COMPACT = (0, 1, 23, 24, 25, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 71, 72, 94, 95)
EXTRA = (0, 1, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 94, 95)
BASE_AGE = 27648
POLL_SKEW = 13
SELECTORS = {0xec: COMPACT, 0xf0: range(96)}


def schedule(phases):
    return ([(phase, poll, command) for phase in phases for poll in (160, 198) for command in range(2)]
            + [(phase, 179, command) for phase in EXTRA for command in range(2)])


def clock_interval(edge, anchor):
    """A Count endpoint alone leaves its CPU half-clock unresolved."""
    return (2 * delta(edge[0], anchor[0]) - half(anchor),
            2 * delta(edge[1], anchor[0]) + 1 - half(anchor))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "PRF1")
                or mailbox["parameter"] not in SELECTORS):
            raise ValueError("Expected a #559 PRF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PRF1 header")
    names = ("magic version stride expected complete flags elapsed source destination "
             "code wr_pc rd_pc poll_pc video")
    header = dict(zip(names.split(), HEADER.unpack_from(raw), strict=True))
    expected, complete = header["expected"], header["complete"]
    schedules = {2 * len(schedule(phases)): schedule(phases) for phases in SELECTORS.values()}
    if ((header["magic"], header["version"], header["stride"]) != (0x50524631, 1, ROW.size)
            or expected not in schedules or complete > expected
            or len(raw) != HEADER.size + complete * ROW.size
            or (mailbox and expected != 2 * len(schedule(SELECTORS[mailbox["parameter"]])))):
        raise ValueError("Invalid PRF1 layout or length")
    arms = schedules[expected]
    order = arms + arms[::-1]
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        age, pad, command, skip, reverse, flags, fault = row[:7]
        phase, poll, planned_command = order[i]
        if (age, pad, command, skip, reverse) != (BASE_AGE, 0, planned_command, 255, i >= len(arms)):
            raise ValueError(f"Unexpected PRF1 schedule at visit {i}")
        stamps = row[14:54]
        guard, wr_offer, rd_offer, first = (stamps[j:j + 3] for j in (0, 4, 19, 34))
        wr, rd = transfer(stamps[7:15], wr_offer), transfer(stamps[22:30], rd_offer)
        first_count = stamps[37]
        visit = dict(phase=phase, poll=poll, command=command, reverse=bool(reverse),
                     flags=flags, fault=fault, bank=row[7:9], ri=row[9],
                     initial_state=row[10:12], final_state=row[12:14],
                     guard=guard, guard_word=stamps[3], wr_offer=wr_offer, wr=wr, wr_ack=stamps[15:19],
                     rd_offer=rd_offer, rd=rd, rd_ack=stamps[30:34], first_taps=first,
                     first_count=first_count, dram=stamps[38], packet=row[54:])
        if all(valid_taps(taps) for taps in (guard, wr_offer, rd_offer, first)):
            guard_to_wr = clocks(guard, 0, wr_offer, 0)
            wr_to_rd = clocks(wr_offer, 0, rd_offer, 0)
            first_poll = clocks(rd_offer, 0, first, 0) + POLL_SKEW
            visit.update(guard_to_wr_clocks=guard_to_wr, guard_to_rd_clocks=guard_to_wr + wr_to_rd,
                         wr_to_rd_clocks=wr_to_rd, poll_offset_clocks=first_poll)
            if "offer_to_mi_si" in rd:
                for name, anchor in (("guard", guard), ("offer", rd_offer)):
                    for edge in ("busy_clear", "mi_si"):
                        visit[f"{name}_to_{edge}_clocks"] = clock_interval(rd[edge], anchor)
            if not flags and ((guard_to_wr, wr_to_rd, first_poll) != (192, 2 * BASE_AGE + phase, poll)
                              or delta(first_count, first[0]) != (half(first) + POLL_SKEW) // 2):
                raise ValueError(f"PRF1 opening differs from its gate at visit {i}")
        elif not flags:
            raise ValueError(f"Missing PRF1 timing taps at visit {i}")
        rows.append(visit)
    header.update(mailbox=mailbox, rows=rows)
    return header


def envelope(intervals):
    return min(lo for lo, _ in intervals), max(hi for _, hi in intervals)


def intersection(intervals):
    return max(lo for lo, _ in intervals), min(hi for _, hi in intervals)


def summarize(packet):
    groups = defaultdict(list)
    print(f"PRF1 {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        if row["flags"]:
            print(f"phase {row['phase']}, start {row['poll']}, command {row['command']}, "
                  f"reverse {row['reverse']}: flags {row['flags']:#x}, sampler fault {row['fault']}")
        if "guard_to_mi_si_clocks" in row:
            groups[row["phase"]].append(row)
    print("Each interval is in CPU clocks. The last two columns intersect both commands, starts and orders.")
    print("phase  from offer busy   from offer MI.SI   from guard busy      from guard MI.SI")
    for phase, rows in sorted(groups.items()):
        span = [envelope([r[f"offer_to_{e}_clocks"] for r in rows]) for e in ("busy_clear", "mi_si")]
        joined = [intersection([r[f"guard_to_{e}_clocks"] for r in rows]) for e in ("busy_clear", "mi_si")]
        overlap = [str((lo, hi)) if lo <= hi else f"gap {lo-hi}" for lo, hi in joined]
        print(f"{phase:5}  {str(span[0]):17} {str(span[1]):19} {overlap[0]:20} {overlap[1]}")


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
