#!/usr/bin/env python3
"""Decode PRF1's settled first RD64B phase and observer sweep."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_parser_rd64 import HEADER, ROW, transfer, valid_taps
from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


COMPACT = (0, 1, 23, 24, 25, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 71, 72, 94, 95)
EXTRA = (0, 1, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 94, 95)
BASE_AGE = 27648
POLL_SKEW = 13
PERIOD = 96
FIRST_SLOT = 717
WARM_CUT = 54
GUARD_SKEW = 3
PUBLICATION_SKEW = 3
TIMING = 0x20
SELECTORS = {0xec: COMPACT, 0xf0: range(96)}
BRIDGE_SCOPE = 0xf4
BRIDGE_ROWS = 16
BRIDGE_STARTS = (160, 179, 198)
BRIDGE_GROUPS = 2 * len(BRIDGE_STARTS)
BRIDGE_RECORD = Struct(">26I")
STATUS_TAP_TO_LW = 9
OFFER_TAP_TO_STORE = 7


def schedule(phases):
    return ([(phase, poll, command) for phase in phases for poll in (160, 198) for command in range(2)]
            + [(phase, 179, command) for phase in EXTRA for command in range(2)])


def clock_interval(edge, anchor):
    """A Count endpoint alone leaves its CPU half-clock unresolved."""
    return (2 * delta(edge[0], anchor[0]) - half(anchor),
            2 * delta(edge[1], anchor[0]) + 1 - half(anchor))


def serial_slot(phase, busy, irq):
    """Return the earliest eligible common slot or zero."""
    lo = max(busy[0], irq[0]) - PUBLICATION_SKEW
    hi = min(busy[1], irq[1])
    if lo > hi:
        return 0
    floor = FIRST_SLOT + (phase >= WARM_CUT + GUARD_SKEW)
    first = max(floor, (lo - GUARD_SKEW + PERIOD - 1) // PERIOD)
    return first if first * PERIOD <= hi + GUARD_SKEW else 0


def bridge_schedule():
    return [(phase, poll, command) for poll in BRIDGE_STARTS for phase in range(49, 57) for command in range(2)]


def bridge_groups(raw, reached):
    groups = []
    for i, values in enumerate(BRIDGE_RECORD.iter_unpack(raw)):
        origin, flags, status, mi, slow = values[:5]
        samples = []
        for phase in range(3):
            j = 5 + phase * 7
            opening, close, word = values[j:j + 3], values[j + 3:j + 6], values[j + 6]
            sample = dict(open=opening, close=close, status=word)
            if valid_taps(opening) and valid_taps(close):
                opening_phase = (2 * delta(opening[0], origin) + half(opening) + STATUS_TAP_TO_LW) % 3
                sample.update(load_phase=opening_phase, latency=clocks(opening, 0, close, 0) - STATUS_TAP_TO_LW)
            samples.append(sample)
        active = i < reached or any(values)
        if active and not flags:
            if ([s.get("load_phase") for s in samples] != [0, 1, 2]
                    or sorted(s.get("latency", -1) for s in samples) != [24, 24, 25]
                    or slow >= 3 or samples[slow]["latency"] != 25):
                raise ValueError(f"PRF1 bridge witness differs from its three load gates in group {i}")
        groups.append(dict(origin=origin, flags=flags, status=status, mi=mi,
                           slow=slow if active and not flags else None, samples=samples))
    return groups


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "PRF1")
                or mailbox["parameter"] not in (*SELECTORS, BRIDGE_SCOPE)):
            raise ValueError("Expected a #559 PRF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PRF1 header")
    names = ("magic version stride expected complete flags elapsed source destination "
             "code wr_pc rd_pc poll_pc video")
    header = dict(zip(names.split(), HEADER.unpack_from(raw), strict=True))
    expected, complete = header["expected"], header["complete"]
    bridge = header["version"] == 3
    schedules = {2 * len(schedule(phases)): schedule(phases) for phases in SELECTORS.values()}
    if bridge:
        schedules = {2 * len(bridge_schedule()): bridge_schedule()}
    row_end = HEADER.size + complete * ROW.size
    witness_size = BRIDGE_GROUPS * BRIDGE_RECORD.size if bridge else 0
    if (header["magic"] != 0x50524631 or header["version"] not in (1, 2, 3) or header["stride"] != ROW.size
            or expected not in schedules or complete > expected
            or len(raw) != row_end + witness_size
            or (mailbox and (mailbox["parameter"] == BRIDGE_SCOPE) != bridge)
            or (mailbox and not bridge and expected != 2 * len(schedule(SELECTORS[mailbox["parameter"]])))):
        raise ValueError("Invalid PRF1 layout or length")
    groups = bridge_groups(raw[row_end:], (complete + BRIDGE_ROWS - 1) // BRIDGE_ROWS) if bridge else []
    arms = schedules[expected]
    order = arms + arms[::-1]
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:row_end])):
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
                     first_count=first_count, dram=stamps[38], serial_slot=stamps[39], packet=row[54:])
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
                candidate = serial_slot(phase, visit["guard_to_busy_clear_clocks"], visit["guard_to_mi_si_clocks"])
                visit["joint_slot"] = candidate
                # Version 1 captures can be regraded. Version 2 publishes
                # the guest's result when the fixture passed all controls.
                if header["version"] >= 2 and not header["flags"] & ~TIMING:
                    if (visit["serial_slot"], bool(flags & TIMING)) != (candidate, not candidate):
                        raise ValueError(f"PRF1 slot verdict differs at visit {i}")
            if not flags and ((guard_to_wr, wr_to_rd, first_poll) != (192, 2 * BASE_AGE + phase, poll)
                              or delta(first_count, first[0]) != (half(first) + POLL_SKEW) // 2):
                raise ValueError(f"PRF1 opening differs from its gate at visit {i}")
        elif not flags:
            raise ValueError(f"Missing PRF1 timing taps at visit {i}")
        if bridge:
            group_index = i // BRIDGE_ROWS
            group = groups[group_index]
            visit["group"] = group_index
            if group["slow"] is not None and valid_taps(guard) and valid_taps(rd_offer):
                slow = group["samples"][group["slow"]]["open"]
                si_phase = (2 * delta(guard[0], slow[0]) + half(guard) - half(slow) - STATUS_TAP_TO_LW) % 3
                dpc_phase = (2 * delta(guard[0], group["origin"]) + half(guard)) % 3
                offer = (si_phase + clocks(guard, 0, rd_offer, 0) + OFFER_TAP_TO_STORE) % 3
                visit.update(guard_si_residue=si_phase, guard_dpc_residue=dpc_phase,
                             rd_store_si_residue=offer, guard_raw_residue=(2 * guard[0] + half(guard)) % 3)
        rows.append(visit)
    header.update(mailbox=mailbox, rows=rows, bridge_groups=groups)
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
    graded = [r["joint_slot"] for r in packet["rows"] if "joint_slot" in r]
    if graded:
        passing = [slot for slot in graded if slot]
        slots = f"; eligible slots {min(passing)}..{max(passing)}" if passing else ""
        print(f"Joint slots {len(passing)}/{len(graded)}{slots}")
    if packet["bridge_groups"]:
        print("Independent quiet SI_STATUS witness relative to DPC (CPU clocks):")
        for i, group in enumerate(packet["bridge_groups"]):
            durations = [s.get("latency") for s in group["samples"]]
            print(f"  group {i}, Count origin {group['origin']:08x}, SI reads {durations}, "
                  f"slow residue {group['slow']}, flags {group['flags']:#x}")
        cohorts = defaultdict(Counter)
        for row in packet["rows"]:
            if "guard_si_residue" in row and row.get("joint_slot"):
                cohorts[row["guard_si_residue"], row["phase"]][row["joint_slot"]] += 1
        print("Guard phase from the slow SI_STATUS load, offer phase, and joint slot counts:")
        for (residue, phase), slots in sorted(cohorts.items()):
            print(f"  SI phase {residue}, offer {phase}: {dict(sorted(slots.items()))}")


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
