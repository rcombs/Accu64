#!/usr/bin/env python3
"""Decode the halted-IMEM throughput grid and retain independent slopes."""

import argparse
from collections import defaultdict
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as mailbox
else:
    from scope_mailbox import decode as mailbox

HEADER = ("magic version profile stride expected count flags origin elapsed runner launch return "
          "imem data h_sync leap ri_final restored").split()
STATES = ("status pc full busy interrupt video ri").split()
WITNESS = ("edge_lo edge_hi guard_open guard_end lo ri hi").split()
ROW = ("groups linear form occupied phase arm flags guard_lo guard_hi guard_open guard_end "
       "ri_before ri_end ri_stamp resume_lo resume_hi open0 open1 open2 close0 close1 close2 "
       "land terminal drain trips mismatch lo hi done clocks expected").split()
HEAD = Struct(">18I")
STATE = Struct(">7I")
RECORD = Struct(">38I")
START = 1880
VISITS = 576
FORMS = ("alu", "mixed", "product")
ARMS = ("paused", "enabled")
BAD_TIMING = 32


def delta(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def interval(lo, hi):
    elapsed = 2 * delta(hi, lo)
    return [elapsed - 1, elapsed + 1]


def timings(r):
    op_half = delta(r["open1"], r["open0"]) - 1
    close_half = delta(r["close1"], r["close0"]) - 1
    launch = 2 * delta(r["open2"], r["guard_hi"]) + op_half
    return dict(open_half=op_half, close_half=close_half, launch_relative_hi=launch,
                launch_relative_bank=[launch - 1, launch + 2 * delta(r["guard_hi"], r["guard_lo"])],
                clock_interval=2 * delta(r["close0"], r["open2"]) + close_half - op_half,
                landing=interval(r["open2"], r["land"]),
                interior=interval(r["land"], r["terminal"]),
                drain=interval(r["terminal"], r["drain"]),
                returned=interval(r["drain"], r["close0"]))


def fit_slope(visits):
    """Fit from the 4- and 16-group measurements, with 1, 64 and 128 held out."""
    if not {4, 16} <= visits.keys():
        return {}
    short = Fraction(visits[16]["clocks"] - visits[4]["clocks"], 12)
    intercept = visits[4]["clocks"] - 4 * short
    return dict(slope=str(short), intercept=str(intercept),
                samples=[dict(groups=n, clocks=r["clocks"],
                              extra=str(r["clocks"] - intercept - n * short))
                         for n, r in sorted(visits.items())])


def slopes(rows):
    cohorts = defaultdict(dict)
    for r in rows:
        if r["done"] and not (r["flags"] & ~BAD_TIMING):
            cohort = (FORMS[r["form"]], r["linear"], r["occupied"], r["phase"], ARMS[r["arm"]])
            cohorts[cohort][r["groups"]] = r
    return [dict(form=key[0], linear=key[1], occupied=key[2], phase=key[3], arm=key[4],
                 **fit_slope(visits)) for key, visits in sorted(cohorts.items())]


def window_pairs(rows):
    cohorts = defaultdict(dict)
    for r in rows:
        if r["done"] and not (r["flags"] & ~BAD_TIMING):
            key = tuple(r[k] for k in ("groups", "linear", "form", "occupied", "phase"))
            cohorts[key][r["arm"]] = r
    pairs = []
    for key, windows in sorted(cohorts.items()):
        if windows.keys() != {0, 1}:
            continue
        paused, enabled = windows[0], windows[1]
        quiet_launch = paused["timing"]["launch_relative_bank"]
        enabled_launch = enabled["timing"]["launch_relative_bank"]
        matched = max(quiet_launch[0], enabled_launch[0]) <= min(quiet_launch[1], enabled_launch[1])
        pairs.append(dict(key=key, matched=matched, paused=paused["clocks"], enabled=enabled["clocks"],
                          difference=enabled["clocks"] - paused["clocks"]))
    return pairs


def decode(raw):
    enclosing = None
    if raw.startswith(b"ASMB"):
        enclosing, raw = mailbox(raw)
    if len(raw) < START:
        raise ValueError("Truncated SMX1 packet")
    head = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    after = HEAD.size + STATE.size
    head["before"] = dict(zip(STATES, STATE.unpack_from(raw, HEAD.size), strict=True))
    head["after"] = dict(zip(STATES, STATE.unpack_from(raw, after), strict=True))
    head["witness"] = [dict(zip(WITNESS, STATE.unpack_from(raw, after + STATE.size * i), strict=True))
                       for i in (1, 2)]
    if ((head["magic"], head["version"], head["stride"]) != (0x534D5831, 1, RECORD.size)
            or head["profile"] not in (0x18, 0x19) or len(raw) != START + head["count"] * RECORD.size):
        raise ValueError("Invalid SMX1 packet")
    if enclosing and (enclosing["id"], enclosing["parameter"], enclosing["status"]) != (4008, head["profile"], 0):
        raise ValueError("Incorrect SMX1 mailbox selection")

    rows = []
    for words in RECORD.iter_unpack(raw[START:]):
        row = dict(zip(ROW, words[:-6], strict=True))
        row["data"] = words[-6:]
        if row["done"]:
            row["timing"] = timings(row)
            early, late = head["witness"]
            if early["ri"] and late["ri"]:
                row["timing"]["fall_from_guard_hi_count"] = [
                    delta(early["lo"], early["edge_hi"]) - delta(row["guard_hi"], row["guard_lo"]),
                    delta(late["hi"], late["edge_lo"]),
                ]
        rows.append(row)
    return dict(header=head, rows=rows, slopes=slopes(rows), window_pairs=window_pairs(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    head = data["header"]
    print(f"SMX1 {head['count']}/{head['expected']} visits, flags {head['flags']:#x}")
    return int(args.check and (head["count"] != VISITS or head["expected"] != VISITS or head["flags"] or
                               any(r["flags"] or not r["done"] for r in data["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
