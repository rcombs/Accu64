#!/usr/bin/env python3
"""Decode #2871 SSL1 register samples and independent serial brackets."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_si_sample_aperture import delta, stamp_cycles
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s16I")
ROW = Struct(">H6B46I")
MODES = ("active", "wire", "sham", "drained", "pilot")
READERS = ("SI_STATUS", "MI_INTR")
CLASSES = ("control", "early", "late", "unresolved")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    magic, version, profile, count, stride, expected, flags, origin, *addresses = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"SSL1", 1, ROW.size) or profile not in (4, 5):
        raise ValueError("Invalid SSL1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 2871, profile):
        raise ValueError("Mailbox and SSL1 selector disagree")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Incorrect SSL1 packet length")
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        gate, issue, place, reader, mode, phase, classification = row[:7]
        failures, clocks, wire, word, restored, restored_mi = row[7:13]
        s = row[13:]
        guard, offer, call = s[7:10], s[11:14], s[18:24]
        if s[38] and not failures & 2:
            if (stamp_cycles(call) != clocks or
                    (2 * (delta(call[0], origin) % 3) + delta(call[1], call[0]) - 1) % 6 != phase or
                    2 * delta(offer[0], guard[0]) + delta(offer[1], offer[0]) - delta(guard[1], guard[0])
                    != 12480 + issue or
                    2 * delta(call[0], offer[0]) + delta(call[1], call[0]) - delta(offer[1], offer[0]) != gate):
                raise ValueError(f"Inconsistent SSL1 Count and half at row {i}")
        wire_bracket = [delta(s[37], guard[0]), delta(s[26], guard[0])] if s[37] else None
        rows.append(dict(index=i, gate=gate, issue=issue, place="IMEM" if place else "cached",
                         reader=READERS[reader], mode=MODES[mode], phase=phase,
                         classification=CLASSES[classification], flags=failures, clocks=clocks,
                         wire_slot=wire or None, wire_bracket=wire_bracket,
                         word=word, restored=restored, restored_mi=restored_mi,
                         pc=s[0], bank=s[3:5], ri=s[5:7], projected=not s[39],
                         guard=guard, guard_word=s[10], offer=offer, store_close=s[14],
                         pilot=s[15:18], call=call, si_terminal=s[24:27], mi_terminal=s[27:30],
                         value=s[30], dependent=s[31], last_busy=[s[37], s[32], s[36]], drained_at=s[33],
                         sample=s[34:36], done=bool(s[38])))
    return dict(profile=profile, flags=flags, expected=expected, origin=origin, addresses=addresses,
                rows=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="Write all clocks and register values")
    parser.add_argument("--check", action="store_true", help="Require the guest verdict and full matrix")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    rows = packet["rows"]
    matrix = defaultdict(Counter)
    for r in rows:
        matrix[r["mode"]][r["classification"]] += 1
    print(f"SSL1 #2871/{packet['profile']}, {len(rows)}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for mode, cohort in sorted(matrix.items()):
        print(f"{mode}: {dict(sorted(cohort.items()))}")
    wires = [r for r in rows if r["mode"] == "wire"]
    print("Independent SI_STATUS completion slots", dict(Counter(r["wire_slot"] for r in wires)))
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check and (packet["flags"] or len(rows) != packet["expected"] or
                       any(r["flags"] or not r["done"] for r in rows) or
                       not passing_result(packet["mailbox"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
