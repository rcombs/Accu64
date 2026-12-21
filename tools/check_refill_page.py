#!/usr/bin/env python3
"""Decode #798/#799 RPG1 diagnostics from RAW or a cold mailbox."""

import argparse
import json
from pathlib import Path
import struct

import scope_mailbox

HEADER = struct.Struct(">64I")
ROW = struct.Struct(">11I")
BANK = 0x10000
MASK = 0xffffffff
ARMS = 16
VISITS = 8
OPS = ("LW", "LWC1")
LAYOUTS = ("within_a", "within_b", "cross", "interleaved")
SETUP = """
magic version id profile stride expected bad lead stage timeout completed
busy_before busy_after h_sync_entry h_sync_live h_sync_after vi_entry vi_live
vi_after ri_entry ri_live ri_after edges physical
""".split()
SAMPLE = "count hash last prime timeout edge_lo edge_hi start after_lo after_hi after_ri".split()


def elapsed(lo, hi):
    return (hi - lo) & MASK


def interval(lo, hi, stamp):
    return [elapsed(hi, stamp), elapsed(lo, stamp)]


def bank_sample(words):
    lo, hi, ri = words
    return dict(lo=lo, hi=hi, ri=ri, bank=bool(ri & BANK))


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short RPG1 header")
    header = HEADER.unpack_from(data)
    setup = dict(zip(SETUP, header))
    if (header[0] != 0x52504731 or setup["version"] != 1 or
            setup["id"] not in (798, 799) or setup["profile"] > (1 if setup["id"] == 798 else 0) or
            setup["stride"] != ROW.size or setup["expected"] != ARMS * VISITS):
        raise ValueError("unsupported RPG1 header")
    complete = setup["completed"]
    if complete > setup["expected"] or len(data) != HEADER.size + complete * ROW.size or setup["edges"] > 10:
        raise ValueError("invalid RPG1 packet size")
    setup["magic"] = "RPG1"
    ai_names = "status length confirmed mi mask".split()
    ai = [dict(zip(ai_names, header[i:i + 5])) for i in (24, 29)]
    edges = [bank_sample(header[i:i + 3]) for i in range(34, 34 + 3 * setup["edges"], 3)]
    periods = [
        [elapsed(a["hi"], b["lo"]), elapsed(a["lo"], b["hi"])]
        for a, b in zip(edges, edges[1:])
    ]
    rows = []
    for i, sample in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, arm = divmod(i, ARMS)
        if visit & 1:
            arm = ARMS - 1 - arm
        op, arm = divmod(arm, 8)
        layout, cold = divmod(arm, 2)
        row = dict(zip(SAMPLE, sample))
        end = (row["start"] + row["count"]) & MASK
        row.update(visit=visit, op=OPS[op], layout=LAYOUTS[layout], cold=bool(cold), end=end,
                   open_age=interval(row["edge_lo"], row["edge_hi"], row["start"]),
                   close_age=interval(row["edge_lo"], row["edge_hi"], end))
        if setup["id"] == 798:
            row["bank_after"] = bank_sample(sample[8:])
            row["bank_read_age"] = [elapsed(end, row["after_lo"]), elapsed(end, row["after_hi"])]
        rows.append(row)
    contrasts = []
    for visit in range(complete // ARMS):
        block = rows[visit * ARMS:(visit + 1) * ARMS]
        samples = {(row["op"], row["layout"], row["cold"]): row["count"] for row in block}
        for op in OPS:
            excess = {layout: samples[op, layout, True] - samples[op, layout, False] for layout in LAYOUTS}
            contrasts.append(dict(visit=visit, op=op, **excess,
                                  interleaved_minus_cross=excess["interleaved"] - excess["cross"]))
    return dict(setup=setup, ai=ai, bank_edges=edges, bank_period_brackets=periods,
                rows=rows, contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete guest result")
    args = parser.parse_args()
    try:
        data = args.capture.read_bytes()
        mailbox = None
        if data.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, data = scope_mailbox.decode(data)
        packet = decode(data)
        setup = packet["setup"]
        if mailbox and (mailbox["id"], mailbox["parameter"]) != (setup["id"], setup["profile"]):
            raise ValueError("RPG1 selection differs from the mailbox")
        print(json.dumps(dict(mailbox=mailbox, **packet), indent=2))
        if args.check and (setup["stage"] != 6 or setup["completed"] != setup["expected"] or
                           setup["bad"] or setup["timeout"]):
            raise ValueError("RPG1 reports an incomplete or invalid fixture")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
