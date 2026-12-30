#!/usr/bin/env python3
"""Decode SCT1's cached PIF write and sham, preserving full reply intervals."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_si_neutral_turn import cpu_age, opening_phase, response_bounds
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s30I")
ROW = Struct(">47I")
SERIAL = 96
REFERENCE_AGE = 2 * 8256


def decode(blob):
    mailbox = None
    if blob[:4] == b"ASMB":
        mailbox, blob = decode_mailbox(blob)
    (magic, version, parameter, count, expected, flags, elapsed, runner, store, read,
     origin, status, mask, dram, restored, *saved) = HEADER.unpack_from(blob)
    if (magic != b"SCT1" or version != 1 or parameter not in (0, 4, 8)
            or count > expected or len(blob) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4065, parameter, 0)):
        raise ValueError("invalid SCT1 header")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        failed, ri_before, ri_after, ack_status, ack_mi, *t = words
        reference, offer, store_close, opened, closed = (t[j:j + 3] for j in range(5, 20, 3))
        issue = cpu_age(opened, reference) + 7
        returned = cpu_age(closed, reference)
        row = dict(index=index, flags=failed, ri=[ri_before, ri_after], ack=[ack_status, ack_mi],
                   write=t[0], read=t[1], age=t[2], gap=t[3], posted=t[4],
                   reference=reference, offer=offer, store_close=store_close,
                   read_open=opened, read_close=closed, reference_value=t[20], read_value=t[21],
                   pre=t[22:24], post=t[24:29], first_status=t[29:32], last_busy=t[32:34],
                   idle=t[34:37], irq=t[37:40], last_no_irq=t[40:42])
        if not failed:
            offered = cpu_age(offer, reference) + 7
            close = cpu_age(store_close, reference)
            if offered != t[2] + 7 or issue - offered != 2 * t[3]:
                raise ValueError(f"SCT1 invalid opening at visit {index}")
            phase = opening_phase(opened, origin)
            row.update(serial_phase=t[2] - REFERENCE_AGE, rcp_phase=phase, offered=offered,
                       issue=issue, returned=returned, issue_residue=issue % SERIAL,
                       return_residue=returned % SERIAL, elapsed=returned - issue,
                       offer_to_close=close - offered, offer_to_read_return=returned - offered)
            row["busy_and_irq"] = response_bounds(row, offer[1] - offer[0] - 1)
        rows.append(row)
    return dict(mailbox=mailbox, parameter=parameter, count=count, expected=expected, flags=flags,
                elapsed_count=elapsed, runner=runner, store=store, read=read, origin=origin,
                status=status, mask=mask, dram=dram, restored=restored, saved=saved, rows=rows)


def compare(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"]:
            key = row["gap"], row["serial_phase"]
            if row["posted"] in cells[key]:
                raise ValueError(f"SCT1 duplicate variant at {key}")
            cells[key][row["posted"]] = row
    pairs = []
    for (gap, phase), pair in sorted(cells.items()):
        if len(pair) != 2:
            continue
        sham, live = pair[0], pair[1]
        if live["issue"] != sham["issue"]:
            raise ValueError(f"SCT1 unmatched serial opening at {(gap, phase)}")
        pairs.append(dict(gap=gap, offer_phase=phase, opening_residue=live["issue_residue"],
                          return_residues=[sham["return_residue"], live["return_residue"]],
                          issue_rcp_phases=[sham["rcp_phase"], live["rcp_phase"]],
                          same_rcp_phase=sham["rcp_phase"] == live["rcp_phase"],
                          store_slot_clocks=[sham["offer_to_close"], live["offer_to_close"]],
                          lw_use_clocks=[sham["elapsed"], live["elapsed"]],
                          signed_clocks=live["elapsed"] - sham["elapsed"],
                          serial_slots=(live["returned"] - sham["returned"] + SERIAL // 2) // SERIAL))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.input.read_bytes())
    pairs = packet["pairs"] = compare(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f'SCT1 /{packet["parameter"]:x} {packet["count"]}/{packet["expected"]}'
          f' flags {packet["flags"]:#x}, restored {packet["restored"]}')
    print("row flags", dict(Counter(row["flags"] for row in packet["rows"])))
    print("matched serial pairs", len(pairs), "also matched CPU/RCP",
          sum(pair["same_rcp_phase"] for pair in pairs))
    for gap in sorted({pair["gap"] for pair in pairs}):
        group = [pair for pair in pairs if pair["gap"] == gap]
        print(f'  +{gap:4} Count: Δ CPU clocks', sorted({pair["signed_clocks"] for pair in group}),
              "serial periods", dict(sorted(Counter(pair["serial_slots"] for pair in group).items())))
    if args.check and (packet["count"] != packet["expected"] or packet["flags"]
                       or not packet["restored"] or 2 * len(pairs) != packet["expected"]
                       or not passing_result(packet["mailbox"])):
        parser.exit(1, "SCT1 scope failed\n")


if __name__ == "__main__":
    main()
