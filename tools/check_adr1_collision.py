#!/usr/bin/env python3
"""Decode ADR1 fixed-PC long walks and compare adjacent refresh prefixes."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path

from check_adjacent_replacement import decode, elapsed
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

BANK_PERIOD = 2979
BANK_PERIOD_MARGIN = 2
FAR_QUIET = -64


def relative(stamp, origin):
    return elapsed(origin - 0x80000000, stamp) - 0x80000000


def overlap(a, b):
    if a is None or b is None:
        return None
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return (lo, hi) if lo <= hi else None


def project_bank(row):
    """Intersect projected line-4 BANK brackets in Count from opening."""
    if not row["bank"]:
        return None, []
    projected = []
    for lo, hi, _, beam in row["bank"]:
        steps = (beam & 0x3fe) // 2 - 2
        since_compare = relative(hi, row["edge"][1])
        if steps < 0 or (since_compare + BANK_PERIOD // 2) // BANK_PERIOD != steps + 1:
            return None, projected
        base = row["stamp"][2] + steps * BANK_PERIOD
        margin = steps * BANK_PERIOD_MARGIN
        projected.append((relative(lo, base) - margin, relative(hi, base) + margin))
    combined = max(b[0] for b in projected), min(b[1] for b in projected)
    return combined if combined[0] <= combined[1] else None, projected


def matched_launch(a, b):
    if a["actual_phase"] != b["actual_phase"]:
        return None
    age = overlap(a["edge_age"], b["edge_age"])
    if age is None:
        return None
    bank = overlap(a["projected_bank"], b["projected_bank"])
    return dict(age=age, bank=bank) if bank is not None else None


def analyze(packet):
    groups = defaultdict(list)
    for index, row in enumerate(packet["rows"]):
        row["index"] = index
        stride = 141 if row["state"] else 75
        quiet = (78 + (row["length"] - 1) * stride + row["actual_phase"] % 3) // 2
        bank, projections = project_bank(row)
        drain_count = (quiet + 8 + (row["actual_phase"] & 1) + 1) // 2
        row.update(quiet=quiet, excess=row["clocks"] - quiet,
                   excess_through_sync=row["through_sync"] - quiet - 8, projected_bank=bank,
                   individual_projections=projections,
                   before_bank=bank is not None and drain_count + 32 <= bank[0] and bank[1] <= BANK_PERIOD - 34)
        if row["phase_ok"] and not row["flags"]:
            groups[row["visit"], row["actual_phase"], row["delay"], row["state"]].append(row)
    for (visit, phase, delay, state), visits in sorted(groups.items()):
        visits.sort(key=lambda row: row["length"])
        for index, row in enumerate(visits):
            if row["excess"] or row["excess_through_sync"]:
                previous = visits[index - 1] if index else None
                match = matched_launch(previous, row) if previous else None
                yield dict(visit=visit, phase=phase, delay=delay, state=state,
                           length=row["length"], index=row["index"], age=row["edge_age"],
                           bank=row["projected_bank"], excess=row["excess"],
                           excess_through_sync=row["excess_through_sync"],
                           previous=previous["length"] if match else None, match=match)
                break


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = args.packet.read_bytes()
        mailbox = None
        if data.startswith(b"ASMB"):
            mailbox, data = decode_mailbox(data)
            if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1589, "ADR1"):
                raise ValueError("Expected a completed #1589 ADR1 mailbox")
        packet = decode(data)
        if not packet["collision"]:
            raise ValueError("Expected an ADR1 long-walk refresh sweep")
        packet["mailbox"] = mailbox
        packet["first_excess"] = list(analyze(packet))
        print(json.dumps(packet, indent=2))
        rows = packet["rows"]
        if args.check and (packet["complete"] != packet["expected"] or packet["flags"] or
                           any(not row["phase_ok"] or row["flags"] for row in rows) or
                           (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError("ADR1 long-walk scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
