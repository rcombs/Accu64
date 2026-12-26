#!/usr/bin/env python3
"""Decode DSR1 multi-line dirty transitions and BANK-matched prefix contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_pi_read_admission import passing_result
from check_ri_dirty_restart import STREAM_HISTORIES, STREAM_PREFIXES, STREAM_PROFILES, STREAM_QUIET, decode
from check_ri_store_admission import projected_edge


def analyze(packet):
    quiet = {}
    cohorts = defaultdict(dict)
    for index, row in enumerate(packet["rows"]):
        if not row["done"] or row["flags"]:
            continue
        row["index"] = index
        row["edge"] = projected_edge(row)
        key = row["falling"], row["actual_phase"], row["dirty"], row["lines"]
        if row["lead"] == STREAM_QUIET:
            quiet[key] = row
        cohorts[row["falling"], row["actual_phase"], row["lead"]][row["dirty"], row["lines"]] = row

    for (falling, phase, lead), cells in cohorts.items():
        for (dirty, lines), row in cells.items():
            control = quiet.get((falling, phase, dirty, lines))
            if control:
                row["quiet_row"] = control["index"]
                row["terminal_excess"] = row["metrics"]["total"] - control["metrics"]["total"]
                row["drain_excess"] = row["metrics"]["drain"] - control["metrics"]["drain"]
        if lead == STREAM_QUIET:
            continue
        for dirty, history in STREAM_HISTORIES.items():
            for lines in STREAM_PREFIXES:
                row = cells.get((dirty, lines))
                if row and (row.get("terminal_excess", 0) or row.get("drain_excess", 0)):
                    yield dict(comparison="first_refresh_excess", falling=falling, phase=phase, lead=lead,
                               history=history, lines=lines, row=row["index"], quiet_row=row["quiet_row"],
                               edge=row["edge"], terminal=row["terminal_excess"], drain=row["drain_excess"])
                    break
        for lines in STREAM_PREFIXES:
            clean = cells.get((24, lines))
            for dirty in (8, 0):
                active = cells.get((dirty, lines))
                if not clean or not active or clean["edge"] is None or active["edge"] is None:
                    continue
                low = max(clean["edge"][0], active["edge"][0])
                high = min(clean["edge"][1], active["edge"][1])
                opening_delta = active["metrics"]["grid_open"] - clean["metrics"]["grid_open"]
                if low <= high and abs(opening_delta) <= 4 and "quiet_row" in active and "quiet_row" in clean:
                    yield dict(comparison="history_minus_clean_refresh_excess", falling=falling, phase=phase,
                               lead=lead, history=active["history"], lines=lines,
                               rows=[active["index"], clean["index"]], edge=[low, high], opening_delta=opening_delta,
                               terminal=active["terminal_excess"] - clean["terminal_excess"],
                               drain=active["drain_excess"] - clean["drain_excess"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in STREAM_PROFILES:
            raise ValueError("Expected the DSR1 dirty-transition stream")
        packet["contrasts"] = list(analyze(packet))
        print(json.dumps(packet, indent=2))
        mailbox = packet["mailbox"]
        if args.check and (packet["flags"] or packet["complete"] != packet["expected"] or
                           (mailbox and not passing_result(mailbox["result"]))):
            raise ValueError("DSR1 dirty-transition qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
