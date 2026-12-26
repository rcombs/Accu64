#!/usr/bin/env python3
"""Decode the IRG1 idle CPU ring RAW packet or cold mailbox."""

import argparse
import json
from pathlib import Path
import struct

import scope_mailbox
from check_idle_ring_prefix import decode as decode_prefix

HEADER = struct.Struct(">33I")
BLOCK = struct.Struct(">39I")
ROW = struct.Struct(">12I")
BANK = 0x10000
BLOCKS = 4
LENGTHS = (64, 512, 2048, 4096)
LEADS = (192, 1088, 1312)
ARMS = len(LENGTHS) * len(LEADS)
MASK = 0xffffffff
HEADER_FIELDS = ("magic version id unroll stride expected attempted flags "
                 "ring code ri_entry ri_exit setup_count elapsed").split()
VIDEO = "control h_sync h_start v_start v_sync intr leap".split()
BLOCK_FIELDS = "visit line busy_before busy_after si_before si_after edges ri".split()
ROW_FIELDS = "edge_lo edge_hi start end final left close_lo close_hi close_ri ran loads lead".split()


def elapsed(start, end):
    return (end - start) & MASK


def decode(data):
    if data[:8] == b"IRG1\0\0\0\2":
        return decode_prefix(data)
    prefix = HEADER.size + BLOCKS * BLOCK.size
    if len(data) < prefix:
        raise ValueError("short IRG1 header")
    header = HEADER.unpack_from(data)
    setup = dict(zip(HEADER_FIELDS, header))
    if (header[0] != 0x49524731 or setup["version"] != 1 or setup["unroll"] not in (16, 32) or
            setup["stride"] != ROW.size or setup["expected"] != BLOCKS * ARMS):
        raise ValueError("unsupported IRG1 header")
    if setup["attempted"] > setup["expected"] or len(data) != prefix + setup["attempted"] * ROW.size:
        raise ValueError("invalid IRG1 packet size")
    setup.update(magic="IRG1", entry=dict(zip(VIDEO, header[14:21])),
                 restored=dict(zip(VIDEO, header[21:28])), park_line=header[28:31],
                 park_current=header[31:33])
    blocks = []
    for w in BLOCK.iter_unpack(data[HEADER.size:prefix]):
        block = dict(zip(BLOCK_FIELDS, w))
        if block["edges"] > 8:
            raise ValueError("invalid IRG1 edge count")
        edges = [dict(lo=w[i], hi=w[i+1], ri=w[i+2], bank=bool(w[i+2] & BANK))
                 for i in range(15, 15 + 3 * block["edges"], 3)]
        block.update(video=dict(zip(VIDEO, w[8:15])), brackets=edges,
                     gaps=[[elapsed(a["hi"], b["lo"]), elapsed(a["lo"], b["hi"])]
                           for a, b in zip(edges, edges[1:])])
        blocks.append(block)
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[prefix:])):
        block_index, arm = divmod(i, ARMS)
        block = blocks[block_index]
        visit, line = divmod(block_index, 2)
        if visit & 1:
            line = 1 - line
            arm = ARMS - 1 - arm
        phase, length = divmod(arm, len(LENGTHS))
        row = dict(zip(ROW_FIELDS, w))
        if (block["visit"], block["line"], row["loads"], row["lead"]) != (visit, line, LENGTHS[length], LEADS[phase]):
            raise ValueError(f"wrong IRG1 row order at index {i}")
        row.update(visit=visit, h_sync=block["video"]["h_sync"], line=line, phase=phase)
        if row["ran"]:
            row.update(count=elapsed(row["start"], row["end"]),
                       age=[elapsed(row["edge_hi"], row["start"]), elapsed(row["edge_lo"], row["start"])],
                       finish_age=[elapsed(row["edge_hi"], row["end"]), elapsed(row["edge_lo"], row["end"])],
                       bank_after=bool(row["close_ri"] & BANK))
        rows.append(row)
    durations = {(r["visit"], r["line"], r["phase"], r["loads"]): r["count"] for r in rows if r["ran"]}
    contrasts = []
    for (visit, line, phase, loads), count in durations.items():
        other = (visit, 1, phase, loads)
        if line == 0 and other in durations:
            contrasts.append(dict(visit=visit, phase=phase, loads=loads, short_minus_long=count - durations[other]))
    return dict(setup=setup, blocks=blocks, rows=rows, contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete fixture and passing guest timing")
    args = parser.parse_args()
    try:
        packet = args.capture.read_bytes()
        mailbox = None
        if packet.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, packet = scope_mailbox.decode(packet)
        report = decode(packet)
        setup = report["setup"]
        if mailbox:
            parameter = setup["profile"] if setup["version"] == 2 else int(setup["unroll"] == 32)
            if mailbox["status"] or (mailbox["id"], mailbox["parameter"]) != (setup["id"], parameter):
                raise ValueError("IRG1 selection differs from mailbox")
        print(json.dumps(dict(mailbox=mailbox, **report), indent=2))
        if args.check:
            if setup["flags"] or setup["attempted"] != setup["expected"]:
                raise ValueError("incomplete or invalid IRG1 fixture")
            if mailbox:
                kind, value, lo, hi = mailbox["result"]
                if kind != 8 or not lo <= value <= hi:
                    raise ValueError("guest timing row did not pass")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
