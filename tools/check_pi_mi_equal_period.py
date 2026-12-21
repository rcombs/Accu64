#!/usr/bin/env python3
"""Decode PEP1 and compare Cause completion and the measured PI/MI periods."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_bulk_return_cadence import (
        HEADER, LENGTHS, PORTS, check_payload, decode_mailbox, decode_row, delta, difference,
        matching_opening, report,
    )
except ImportError:
    from check_pi_bulk_return_cadence import (
        HEADER, LENGTHS, PORTS, check_payload, decode_mailbox, decode_row, delta, difference,
        matching_opening, report,
    )

ROW = Struct(">45I")
ARMS = {
    "cause": (0, 32, 0), "pi-status": (1, 32, 0), "mi-short": (3, 42, 0),
    "mi-equal": (3, 44, 0), "mi-long": (3, 46, 0), "mi-early": (3, 44, 2),
}
COMPACT = ("cause", "pi-status", "mi-equal", "mi-early")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (2507, "PEP1"):
            raise ValueError("Expected the #2507 PEP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PEP1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, _, _, profile = h[:8]
    if (magic, version, stride) != (0x50455031, 1, ROW.size) or profile not in (0, 1, 2):
        raise ValueError("Unknown PEP1 packet layout")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError("PEP1 mailbox profile mismatch")
    cells = list(ARMS if profile else COMPACT)
    order = [(visit, name) for visit in range(2 if profile else 1)
             for name in (reversed(cells) if bool(visit) ^ (profile == 2) else cells)]
    lengths = LENGTHS if profile else (8192,)
    if complete > expected or expected != len(order) or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid PEP1 packet length")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, name = order[index]
        port, slots, early = ARMS[name]
        if (words[0], words[1], words[3], words[42], words[44]) != (
            visit, lengths[-1], port, slots, h[31] - 4 * early
        ):
            raise ValueError(f"Unexpected PEP1 visit at row {index}")
        row = decode_row(words, 2)
        if not row["flags"] and row["poll_address"] != PORTS[port]:
            raise ValueError(f"PEP1 poll address mismatch at row {index}")
        span = delta(row["last_slot"][0], row["slot_preentry"])
        intervals = row["poll_count"] - 1
        period = ((span - 2) / intervals, (span - 1) / intervals) if intervals > 0 else None
        rows.append(dict(row, arm=name, read_pc=words[44], early_slots=early, period=period))
    return report(h, lengths, mailbox, rows)


def contrasts(packet):
    cohorts = {}
    for row in packet["rows"]:
        if not row["flags"]:
            cohorts.setdefault(row["visit"], {})[row["arm"]] = row
    pairs = []
    for visit, arms in cohorts.items():
        for name, sample in arms.items():
            if name == "cause":
                continue
            for base in ("cause", "pi-status") if name.startswith("mi-") else ("cause",):
                if base not in arms:
                    continue
                control = arms[base]
                pairs.append(dict(visit=visit, contrast=(name, base), opening=matching_opening(control, sample),
                                  count=difference(sample["completion"], control["completion"]),
                                  period_delta=difference(sample["period"], control["period"])))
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
        pairs = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} flags {packet['flags']:#x}, "
              f"{sum(p['opening'] is not None for p in pairs)}/{len(pairs)} launch-matched comparisons")
        for row in packet["rows"]:
            period = tuple(round(n, 6) for n in row["period"]) if row["period"] else None
            signed = [p["count"] for p in pairs if (p["visit"], p["contrast"]) ==
                      (row["visit"], (row["arm"], "cause")) and p["opening"] is not None]
            print(f"  {row['visit']} {row['arm']:9} {row['slots']:2} slots {row['completion']}, "
                  f"period {period}, last spacing {row['final_spacing']}, polls {row['poll_count']}, "
                  f"signed {signed}, flags {row['flags']:#x}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
