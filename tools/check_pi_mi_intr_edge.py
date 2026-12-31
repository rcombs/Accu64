#!/usr/bin/env python3
"""Decode isolated MI interrupt samples and their independent source witnesses."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">30I")
ROW = Struct(">35I2i8I")
MODES = ("pi-edge", "reply-timing", "sp-edge")
PORTS = ("MI_INTR", "source status", "Cause", "MI_VERSION")
MASK32 = 0xFFFFFFFF


def delta(new, old):
    return (new - old) & MASK32


def decode(packet):
    mailbox = None
    if packet[:4] != b"MIE1":
        mailbox, packet = decode_mailbox(packet)
    if len(packet) < HEADER.size:
        raise ValueError("short MIE1 header")
    (magic, version, stride, expected, count, flags, profile, elapsed,
     page_base, destination, *rest) = HEADER.unpack_from(packet)
    domain = rest[:4]
    origin, offer, sample, vi, h_start, current, ri_before, ri_after = rest[4:12]
    mode, mask, pending, version_word, status, sp_initial, sp_pc, sp_final = rest[12:]
    if (magic != int.from_bytes(b"MIE1", "big") or version != 1 or stride != ROW.size
            or count > expected or mode >= len(MODES) or len(packet) != HEADER.size + count * stride):
        raise ValueError("invalid MIE1 schema")

    rows = []
    for raw in ROW.iter_unpack(packet[HEADER.size:]):
        dependent, bank, length, lead, port, opening, bad = raw[:7]
        if port >= len(PORTS):
            raise ValueError("invalid MIE1 port")
        clock = raw[7:35]
        phase = clock[3] & 7
        prior, anchor = clock[5:8], clock[8:11]
        offer_stamps, offer_close = clock[11:14], clock[14]
        stamps, post, follow, tap = clock[15:18], clock[18:21], clock[21:24], clock[24:27]
        open_half = delta(stamps[1], stamps[0]) - 1
        close_half = delta(stamps[2], tap[1]) - 1
        offer_half = delta(offer_stamps[1], offer_stamps[0]) - 1
        span = 2 * delta(tap[1], tap[0]) + close_half - open_half
        actual_phase = 2 * (delta(offer_stamps[2], origin) % 3) + offer_half
        realized = 2 * delta(tap[0], offer_stamps[2]) + open_half - offer_half
        cart, dram, status_end, mi_end, cause, mismatches, guards, hash_value = raw[37:]
        raw_value = tap[2]
        bit = (1 if mode == 2 else 16) if port == 0 else (2 if mode == 2 else 8)
        rows.append(dict(dependent=bool(dependent), bank=bank, length=length, lead=lead, port=PORTS[port],
                         opening=opening, flags=bad, offer_phase=phase, actual_offer_phase=actual_phase,
                         issue_phase=(actual_phase + realized + 1) % 6, actual_opening=realized,
                         open_half=open_half, close_half=close_half, span=span, value=raw_value,
                         visible=bool(raw_value & bit) if port in (0, 1) else None, complete=bool(clock[27]),
                         offer_stamps=offer_stamps, offer_close=offer_close, tap=tap, stamps=stamps,
                         prior=prior, anchor=anchor, post=post, follow=follow, edge=raw[35:37],
                         cart=cart, dram=dram, status=status_end, pending=mi_end, cause=cause,
                         mismatches=mismatches, guards=guards, hash=hash_value))
    report = dict(mailbox=mailbox, mode=MODES[mode], profile=profile, expected=expected, flags=flags, elapsed=elapsed,
                  origin=origin, offer_pc=offer, sample_pc=sample, video=[vi, h_start, current],
                  ri=[ri_before, ri_after], mask=mask, pending=pending, version=version_word, rows=rows)
    if mode == 2:
        report.update(saved_cpu_status=status, sp=[sp_initial, sp_pc, sp_final])
    else:
        report.update(page_base=page_base, destination=destination, domain=domain)
    return report


def summarize(data):
    cells = defaultdict(list)
    for row in data["rows"]:
        cells[row["offer_phase"], row["port"], row["dependent"]].append(row)
    summary = []
    for (phase, port, dep), rows in sorted(cells.items()):
        clear = [r["opening"] for r in rows if r["visible"] is False]
        set_at = [r["opening"] for r in rows if r["visible"] is True]
        summary.append(dict(phase=phase, port=port, dependent=dep,
                            last_clear=max(clear, default=None), first_set=min(set_at, default=None),
                            spans=sorted({(r["issue_phase"] % 3, r["span"]) for r in rows})))
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest verdict")
    parser.add_argument("--summary", action="store_true", help="Print cuts and span classes by phase")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["summary"] = summarize(data)
    bad = (data["flags"] or len(data["rows"]) != data["expected"]
           or any(r["flags"] or r["actual_offer_phase"] != r["offer_phase"] or r["actual_opening"] != r["opening"]
                  for r in data["rows"]))
    if args.summary:
        del data["rows"]
    print(json.dumps(data, indent=2))
    return int(args.check and (bad or not data["mailbox"] or not passing_result(data["mailbox"])))


if __name__ == "__main__":
    raise SystemExit(main())
