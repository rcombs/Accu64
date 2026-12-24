#!/usr/bin/env python3
"""Decode the #559 early direct PIF read and its absolute Count phase."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, TEST_ID, clocks, delta, half
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">34I")
ROW = Struct(">14I")
POSITIONS = 6
READS = 1 + 2 * POSITIONS
RECOVERED = 8192
SCOPE = 0x28
MIN_READ_CLOCKS = 1958


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, TEST_ID, SCOPE, "SBP1"):
            raise ValueError("Expected a #559 parameter 28 SBP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SBP1 header")
    words = HEADER.unpack_from(raw)
    fields = ("magic version flags complete expected stride code load region reset elf_stamp elf_count elf_si elf_mi "
              "count_begin count_end status_before status_after cause_before cause_after mask_before mask_after "
              "busy_before busy_after ri_before ri_after vi_before vi_after").split()
    p = dict(zip(fields, words[:28], strict=True))
    if ((p["magic"], p["version"], p["expected"], p["stride"]) != (0x53425031, 1, READS, ROW.size)
            or p["complete"] > READS or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("Invalid SBP1 layout or size")
    p["ipl3"] = dict(zip(("magic", "first", "before_reset", "after_reset", "stage2_offer", "stage2_entry"),
                         words[28:], strict=True))
    p["mailbox"] = mailbox
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        gate, flags, before_si, before_mi = w[:4]
        issue, close = w[4:7], w[7:10]
        value, after_si, after_mi, done = w[10:]
        if i:
            position = i - 1 if i <= POSITIONS else READS - 1 - i
            ready = rows[-1]["close"][0] + RECOVERED
            expected_gate = ((ready + PERIOD - 1) // PERIOD) * PERIOD + (PERIOD // POSITIONS) * position
        else:
            expected_gate = 0
        if gate != expected_gate:
            raise ValueError(f"Unexpected SBP1 gate at row {i}")
        r = dict(visit=i, gate=gate, flags=flags, before_si=before_si, before_mi=before_mi,
                 issue=issue, close=close, value=value, after_si=after_si, after_mi=after_mi, done=done)
        if done and all(half(t) in (0, 1) and delta(t[2], t[0]) == 3 for t in (issue, close)):
            r.update(open_half=half(issue), close_half=half(close),
                     open_count_mod48=issue[2] % PERIOD, close_count_mod48=close[0] % PERIOD,
                     open_residue=(2 * issue[2] + half(issue)) % (2 * PERIOD),
                     close_residue=(2 * close[0] + half(close)) % (2 * PERIOD),
                     clocks=clocks(issue, 2, close, 0))
        elif not flags and not p["flags"]:
            raise ValueError(f"Malformed SBP1 stamps at row {i}")
        rows.append(r)
    if rows and "close_residue" in rows[0]:
        phase = rows[0]["close_residue"]
        for row in rows:
            if "clocks" in row:
                wait = (phase - row["open_residue"] - MIN_READ_CLOCKS) % (2 * PERIOD)
                row["earliest_clocks"] = MIN_READ_CLOCKS + wait
                row["clocks_after_earliest"] = row["clocks"] - row["earliest_clocks"]
    p["rows"] = rows
    return p


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing capture")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["flags"] or p["complete"] != READS or any(row["flags"] for row in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
