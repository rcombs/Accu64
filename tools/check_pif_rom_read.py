#!/usr/bin/env python3
"""Report the post-boot #1286 PRR1 load and service-cadence measurements."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = {1: Struct(">16I"), 2: Struct(">17I")}
ROW = {1: Struct(">29I"), 2: Struct(">33I")}
PERIOD = 96  # CPU clocks
ARMS = (
    "alu", "status", "ram", "rom-first", "rom-last",
    "status-status", "ram-ram", "rom-first-first", "rom-last-last",
    "rom-first-ram", "rom-last-ram", "ram-rom-first", "ram-rom-last",
)
RESIDUES = {1: (0, 1, 5, 11, 17, 23, 29, 35, 41, 47),
            2: (0, 1, 2, 5, 11, 17, 23, 29, 30, 35, 41, 47)}


def half(stamps):
    return (stamps[1] - stamps[0]) % (1 << 32) - 1


def clocks(earlier, a, later, b):
    return 2 * ((later[b] - earlier[a]) % (1 << 32)) + half(later) - half(earlier)


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = mailbox_decode(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1286, "PRR1"):
            raise ValueError("expected a #1286 PRR1 mailbox")
    version = int.from_bytes(blob[4:8], "big")
    if version not in HEADER or len(blob) < HEADER[version].size or blob[:4] != b"PRR1":
        raise ValueError("truncated PRR1 header")
    layout, row_struct = HEADER[version], ROW[version]
    header = dict(zip(
        "magic version expected complete flags stride code first_pc second_pc elapsed "
        "initial_status initial_mi final_status final_mi ram_before ram_after profile".split(),
        layout.unpack_from(blob)))
    profile = header.get("profile", 1)
    residues = RESIDUES[version]
    total = len(residues) * len(ARMS)
    if (profile not in (1, 2) or header["expected"] != (2 if profile == 1 else 4) * total or
        header["stride"] != row_struct.size or header["complete"] > header["expected"] or
        len(blob) != layout.size + row_struct.size * header["complete"]):
        raise ValueError("unexpected PRR1 layout or length")
    if mailbox:
        if mailbox["parameter"] != profile:
            raise ValueError("PRR1 profile differs from the mailbox selection")
        header["result"] = mailbox["result"]
    rows = []
    for index, fields in enumerate(row_struct.iter_unpack(blob[layout.size:])):
        visit, residue, arm, flags, first, second = fields[:6]
        expected_visit, cell = divmod(index, total)
        if expected_visit % 2:
            cell = total - 1 - cell
        if (visit, residue, arm) != (expected_visit, residues[cell // len(ARMS)], cell % len(ARMS)):
            raise ValueError(f"unexpected PRR1 order in row {index}")
        edge = fields[6:8] if version == 2 else None
        ri = fields[8:10] if version == 2 else None
        raw = fields[10 if version == 2 else 6:]
        pre_status, pre_mi, quiet = raw[:3]
        anchor_open, anchor_close, anchor_value = raw[3:6], raw[6:9], raw[9]
        opening, closing = raw[10:13], raw[13:16]
        first_use, second_use, first_value, second_value, post_status, post_mi, post_count = raw[16:]
        sampled = all(0 <= half(stamps) <= 1 and (stamps[2] - stamps[0]) % (1 << 32) == 3
                      for stamps in (opening, closing, anchor_open, anchor_close))
        elapsed = clocks(opening, 2, closing, 0) if sampled else None
        anchor_elapsed = clocks(anchor_open, 2, anchor_close, 0) if sampled else None
        anchor_gap = clocks(anchor_close, 0, opening, 2) if sampled else None
        # Single LW leaves an ALU slot after its dependent consume. Remove
        # those two CPU clocks when comparing its close to the PIF grid.
        return_phase = ((clocks(anchor_close, 0, closing, 0) - (0 if second else 2)) % PERIOD
                        if first and sampled else None)
        rows.append(dict(visit=visit, residue=residue, arm=ARMS[arm], flags=flags, edge=edge, ri=ri,
                         first=first, second=second, pre_status=pre_status, pre_mi=pre_mi,
                         quiet=quiet, anchor_open=anchor_open, anchor_close=anchor_close,
                         anchor_value=anchor_value, opening=opening, closing=closing,
                         first_use=first_use, second_use=second_use,
                         first_value=first_value, second_value=second_value,
                         post_status=post_status, post_mi=post_mi, post_count=post_count,
                         elapsed=elapsed, anchor_elapsed=anchor_elapsed, anchor_gap=anchor_gap,
                         return_phase=return_phase))
    return dict(header=header, rows=rows)


def report(packet):
    header, rows = packet["header"], packet["rows"]
    print(f"PRR1 {header['complete']}/{header['expected']} rows; flags 0x{header['flags']:x}")
    residues = RESIDUES[header["version"]]
    cohorts = [("Refresh enabled", rows)]
    if header.get("profile") == 2:
        cohorts = [("Refresh enabled", [r for r in rows if r["visit"] in (0, 3)]),
                   ("Refresh paused", [r for r in rows if r["visit"] in (1, 2)])]
    for label, cohort in cohorts:
        print(f"{label}. CPU clocks by Count residue (reciprocal visits combined)")
        print("                     " + " ".join(f"{residue:>9}" for residue in residues))
        for arm in ARMS:
            values = [sorted({r["elapsed"] for r in cohort if r["arm"] == arm and r["residue"] == residue
                              and r["elapsed"] is not None}) for residue in residues]
            print(f"{arm:<20} " + " ".join(f"{'/'.join(map(str, clocks)):>9}" for clocks in values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include every timestamp and observed value")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        report(packet)


if __name__ == "__main__":
    main()
