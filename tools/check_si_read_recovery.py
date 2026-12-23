#!/usr/bin/env python3
"""Decode the #559 SIR1 direct PIF recovery sweep."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_si_idle_read import FINAL, FIRST, HISTORY, TEST_ID, delta
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">47I")
ROW = Struct(">27I")
PERIOD = 48
ARMS = (
    ("last-to-last-settled", FINAL, FINAL, 8192),
    ("last-to-last", FINAL, FINAL, 486),
    ("word1-to-first", HISTORY, FIRST, 486),
    ("word1-to-last", HISTORY, FINAL, 486),
)
CELLS = len(ARMS) * PERIOD
ROWS = 2 * CELLS


def half(taps):
    return delta(taps[1], taps[0]) - 1


def clocks(a, i, b, j):
    return 2 * delta(b[j], a[i]) + half(b) - half(a)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST_ID, "SIR1"):
            raise ValueError("Expected a #559 SIR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SIR1 header")
    h = HEADER.unpack_from(raw)
    fields = ("magic version flags complete expected stride automatic elapsed code prior_pc target_pc "
              "initial_status initial_mi final_status final_mi")
    p = dict(zip(fields.split(), h))
    if ((p["magic"], p["version"], p["stride"], p["expected"]) != (0x53495231, 1, ROW.size, ROWS)
            or p["automatic"] not in (0, 1) or p["complete"] > ROWS
            or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("Invalid SIR1 layout or length")
    if mailbox and mailbox["parameter"] != 0x20 + 4 * p["automatic"]:
        raise ValueError("SIR1 refresh mode differs from the selected parameter")
    p.update(before=h[15:31], after=h[31:47], mailbox=mailbox, rows=[])

    for n, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(n, CELLS)
        arm, offset = divmod(CELLS - 1 - slot if visit else slot, PERIOD)
        name, prior, target, base = ARMS[arm]
        if w[:3] != (visit, arm, base + offset):
            raise ValueError(f"Unexpected SIR1 arm at row {n}")
        po, pc, to, tc = w[13:16], w[16:19], w[19:22], w[22:25]
        row = dict(visit=visit, arm=name, requested_gap=w[2], flags=w[3], edge=w[4:6],
                   pre_status=w[6], pre_mi=w[7], post_status=w[8], post_mi=w[9], ri=w[10:12],
                   quiet=w[12], prior_open=po, prior_close=pc, issue=to, close=tc,
                   prior_value=w[25], target_value=w[26], prior=prior, target=target)
        if all(half(t) in (0, 1) and delta(t[2], t[0]) == 3 for t in (po, pc, to, tc)):
            gap = clocks(pc, 0, to, 2)
            return_delta = clocks(pc, 0, tc, 0)
            row.update(gap_clocks=gap, issue_phase=gap % (2 * PERIOD),
                       return_clocks=return_delta, residue=return_delta % (2 * PERIOD),
                       prior_clocks=clocks(po, 2, pc, 0), target_clocks=clocks(to, 2, tc, 0),
                       ri_age=delta(po[2], w[5]))
        elif not w[3] and not p["flags"]:
            raise ValueError(f"Malformed SIR1 Count stamps at row {n}")
        p["rows"].append(row)
    return p


def summarize(p):
    groups = {}
    for name, *_ in ARMS:
        rows = [r for r in p["rows"] if r["arm"] == name and "residue" in r]
        groups[name] = {
            "issues": len({r["issue_phase"] for r in rows}),
            "residue": dict(Counter(r["residue"] for r in rows)),
            "close": dict(Counter(r["return_clocks"] for r in rows)),
        }
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a complete, passing scope")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    groups = summarize(p)
    if args.json:
        print(json.dumps(p | {"summary": groups}, indent=2))
    else:
        print(f"{args.packet}: {p['complete']}/{p['expected']}, flags {p['flags']:#x}, refresh {'on' if p['automatic'] else 'paused'}")
        for name, group in groups.items():
            print(f"{name}: {group['issues']} issue phases, {group['residue']} close residues, {group['close']} return clocks")
    return bool(args.check and (p["flags"] or p["complete"] != p["expected"] or p["before"] != p["after"]))


if __name__ == "__main__":
    raise SystemExit(main())
