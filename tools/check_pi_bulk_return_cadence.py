#!/usr/bin/env python3
"""Decode PBR1 and compare launch-matched PI completion and poll cadence."""

import argparse
from itertools import combinations
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_bulk_status_poll import check_source, delta, difference
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_bulk_status_poll import check_source, delta, difference
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">36I")
ROW = Struct(">44I")
MODES = ("cause", "pi-status", "pi-dom1-lat", "mi-intr")
PORTS = (0, 0xA4600010, 0xA4600014, 0xA4300008)
LENGTHS = (4096, 32768, 131072)


def decode_row(w, version):
    visit, length, age, mode, row_flags = w[:5]
    slots, previous_cause = w[42:44]
    issue_lo, issue_hi = w[15:17]
    half = delta(w[14], w[13]) - 1
    phase = (2 * (issue_lo % 3) + half) % 6 if half in (0, 1) and delta(issue_lo, w[13]) == 4 else None
    cause_last, cause_close = w[20:22]
    last_read, previous_read, last_read_close = w[17], w[19], w[27]
    status_names = ("start_pi", "start_mi", "end_pi", "end_mi", "end_dram", "end_cart", "ack_pi", "ack_mi")
    return dict(visit=visit, length=length, age=age, mode=MODES[mode], slots=slots, flags=row_flags,
                prime=(w[6], *w[10:13]), posted_length=w[5], backedge=w[7], poll_address=w[8],
                ri=(w[9], w[38]), edge=w[24:26], issue=(issue_lo, issue_hi), phase=phase,
                phase_stamps=w[13:16], launch_age=(delta(issue_lo, w[25]), delta(issue_hi, w[24])),
                previous_slot=(previous_read, cause_last), last_slot=(last_read, last_read_close),
                slot_preentry=w[26], final_spacing=delta(last_read, previous_read), poll_count=w[18],
                mean_spacing=delta(last_read, w[26]) / (w[18] - 1) if w[18] > 1 else None,
                cause=(cause_last, last_read_close, cause_close, w[22]),
                previous_cause=previous_cause if version >= 2 else None,
                completion=(delta(cause_last, issue_hi), delta(cause_close, issue_lo)),
                mismatches=w[39], guards=w[40], hash=w[41], **dict(zip(status_names, w[30:38])))


def report(h, lengths, mailbox, rows):
    _, version, _, complete, expected, flags, elapsed, profile = h[:8]
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags,
                elapsed_count=elapsed, profile=profile, version=version, source=h[9], dest=h[10], code=h[13],
                offer=h[14], poll=h[15], domain=h[18:22], initial=h[22:31], read_pc=h[31], cause_pc=h[32],
                reference=dict(zip(lengths, h[33:36])), rows=rows)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (2505, "PBR1"):
            raise ValueError("Expected the #2505 PBR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PBR1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if magic != 0x50425231 or version not in (1, 2, 3, 4) or stride != ROW.size or profile not in (0, 1, 2):
        raise ValueError("Unknown PBR1 packet layout")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError("PBR1 mailbox profile mismatch")
    cells = [(slots, mode) for slots in (32, 34) for mode in range(len(MODES))]
    order = [(visit, *cell) for visit in range(2 if profile else 1)
             for cell in (reversed(cells) if bool(visit) ^ (profile == 2) else cells)]
    compact_lengths = {1: LENGTHS[:2], 2: LENGTHS[:2], 3: (4096,), 4: (8192,)}
    lengths = LENGTHS if profile else compact_lengths[version]
    transfer_bytes = lengths[-1]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid PBR1 packet length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, length, _, mode, row_flags = w[:5]
        slots = w[42]
        if (visit, slots, mode) != order[index] or length != transfer_bytes:
            raise ValueError(f"Unexpected PBR1 visit at row {index}")
        if not row_flags and w[8] != PORTS[mode]:
            raise ValueError(f"PBR1 poll address mismatch at row {index}")
        rows.append(decode_row(w, version))
    return report(h, lengths, mailbox, rows)


def check_payload(packet, rom):
    """Authenticate the staged CPU cartridge reference against the scoped ROM."""
    check_source(packet, rom, lengths=packet["reference"])


def matching_opening(left, right):
    lo = max(left["launch_age"][0], right["launch_age"][0])
    hi = min(left["launch_age"][1], right["launch_age"][1])
    if (lo <= hi and left["phase"] is not None and left["phase"] == right["phase"]
            and left["ri"][0] == right["ri"][0]):
        return lo, hi
    return None


def contrasts(packet):
    cohorts = {}
    for row in packet["rows"]:
        if not row["flags"]:
            key = (row["visit"], row["length"], row["slots"])
            cohorts.setdefault(key, {})[row["mode"]] = row
    pairs = []
    for (visit, length, slots), rows in cohorts.items():
        for a, b in combinations(MODES, 2):
            if a not in rows or b not in rows:
                continue
            left, right = rows[a], rows[b]
            pairs.append(dict(visit=visit, length=length, slots=slots, contrast=(b, a),
                              opening=matching_opening(left, right),
                              count=difference(right["completion"], left["completion"])))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    rom = args.rom.read_bytes() if args.rom else None
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        if rom is not None:
            check_payload(packet, rom)
        signed = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=signed)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} flags {packet['flags']:#x}, "
              f"{sum(p['opening'] is not None for p in signed)}/{len(signed)} launch-matched comparisons")
        for row in packet["rows"]:
            matches = [p for p in signed if p["visit"] == row["visit"] and p["slots"] == row["slots"]
                       and p["contrast"] == (row["mode"], "cause") and p["opening"] is not None]
            print(f"  {row['visit']} {row['length']:6} B {row['slots']:2} slots {row['mode']:11} "
                  f"completion {row['completion']}, signed {matches[0]['count'] if matches else None}, "
                  f"{row['poll_count']} polls, last spacing {row['final_spacing']}, flags {row['flags']:#x}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
