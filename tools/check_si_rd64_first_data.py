#!/usr/bin/env python3
"""Decode the PFD1 same-exchange first-data and SI retirement brackets."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_parser_phase import clock_interval, envelope
from check_si_parser_rd64 import ROW, transfer, valid_taps
from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


HEADER_NAMES = ("magic version stride expected complete flags elapsed source destination code wr_pc rd_pc "
                "load_pc poll_pc origin video").split()
HEADER = Struct(f">{len(HEADER_NAMES)}I")
ROW_NAMES = ("neg_open neg_close pos_open pos_close value last_close samples unexpected "
             "observer automatic ri_after initial").split()
ROW_EXTRA = Struct(f">{len(ROW_NAMES)}I")
OBSERVERS = ("terminal", "neighbor", "first-word")
STRIDE = ROW.size + ROW_EXTRA.size


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, 559, 0xf8, "PFD1"):
            raise ValueError("Expected a #559 PFD1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PFD1 header")
    header = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw), strict=True))
    expected, complete = header["expected"], header["complete"]
    if ((header["magic"], header["version"], header["stride"]) != (0x50464431, 1, STRIDE)
            or expected != 384 or complete > expected or len(raw) != HEADER.size + complete * STRIDE):
        raise ValueError("Invalid PFD1 layout or length")
    visits = []
    for i in range(complete):
        offset = HEADER.size + i * STRIDE
        row = ROW.unpack_from(raw, offset)
        visit = dict(zip(ROW_NAMES, ROW_EXTRA.unpack_from(raw, offset + ROW.size), strict=True))
        reverse = (i // 6) % 2
        arm = 5 - i % 6 if reverse else i % 6
        if (*row[:5], visit["observer"], visit["automatic"]) != (27648, 0, 1, 255, reverse, arm % 3, arm < 3):
            raise ValueError(f"Unexpected PFD1 schedule at visit {i}")
        stamps = row[14:54]
        guard, wr_offer, rd_offer, guard_open = (stamps[j:j + 3] for j in (0, 4, 19, 34))
        wr, rd = transfer(stamps[7:15], wr_offer), transfer(stamps[22:30], rd_offer)
        visit.update(index=i, reverse=bool(reverse), flags=row[5], fault=row[6], bank=row[7:9],
                     ri_before=row[9], initial_state=row[10:12], final_state=row[12:14],
                     guard=guard, guard_word=stamps[3], guard_open=guard_open,
                     wr_offer=wr_offer, wr=wr, wr_ack=stamps[15:19], rd_offer=rd_offer, rd=rd, rd_ack=stamps[30:34],
                     terminal_first=stamps[37], dram=stamps[38], packet=row[54:])
        if all(valid_taps(taps) for taps in (guard_open, guard, wr_offer, rd_offer)):
            phase = (2 * delta(guard_open[0], header["origin"]) + half(guard_open)) % 6
            visit.update(guard_open_phase=phase, guard_half=half(guard), offer_half=half(rd_offer),
                         guard_to_wr=clocks(guard, 0, wr_offer, 0), wr_to_rd=clocks(wr_offer, 0, rd_offer, 0))
            if "offer_to_mi_si" in rd:
                for edge in ("busy_clear", "mi_si"):
                    visit[edge] = clock_interval(rd[edge], rd_offer)
                # Use both latches and the same possible publication/guard skew as PRF1.
                busy = clock_interval(rd["busy_clear"], guard)
                irq = clock_interval(rd["mi_si"], guard)
                lo, hi = max(busy[0], irq[0]) - 3, min(busy[1], irq[1]) + 3
                visit["terminal_slots"] = list(range(-(-lo // 96), hi // 96 + 1))
            if visit["neg_open"] and visit["pos_close"]:
                visit["first_word"] = clock_interval((visit["neg_open"], visit["pos_close"]), rd_offer)
                if "busy_clear" in visit:
                    for edge in ("busy_clear", "mi_si"):
                        end, first = visit[edge], visit["first_word"]
                        visit[f"first_to_{edge}"] = (end[0] - first[1], end[1] - first[0])
        visits.append(visit)
    return header | dict(mailbox=mailbox, rows=visits)


def summarize(packet):
    print(f"PFD1 {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    groups = defaultdict(list)
    for row in packet["rows"]:
        groups[row["automatic"], row["observer"]].append(row)
    for (automatic, observer), rows in sorted(groups.items()):
        print(f"{'refresh on' if automatic else 'refresh paused'}, {OBSERVERS[observer]}, {len(rows)} visits")
        print(f"  verdicts {dict(Counter((hex(r['flags']), r['fault']) for r in rows))}")
        for key in ("first_word", "busy_clear", "mi_si", "first_to_busy_clear", "first_to_mi_si"):
            intervals = [r[key] for r in rows if key in r]
            if intervals:
                print(f"  {key:20} {envelope(intervals)} CPU clocks ({len(intervals)} brackets)")
        slots = Counter(tuple(r["terminal_slots"]) for r in rows if "terminal_slots" in r)
        print(f"  compatible terminal slots {dict(sorted(slots.items()))}")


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
    mailbox = packet["mailbox"]
    return bool(args.check and (packet["flags"] or packet["complete"] != packet["expected"]
                               or (mailbox is not None and mailbox["result"][1])))


if __name__ == "__main__":
    raise SystemExit(main())
