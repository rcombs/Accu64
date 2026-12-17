#!/usr/bin/env python3
"""Decode fixed-layout TLP1 two-load and SP parcel progress comparisons."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_instruction_miss import elapsed, timing
from scope_mailbox import decode as decode_mailbox

ID = 1536
SHORT_ID = 1570
MAGIC = 0x544C5031
TRANSFERS = ("dry", "read128", "read320")
MODES = ("lw", "ori", "local", "cursor")
SLOTS = (60, 62, 64, 68, 72, 76, 80, 84, 88, 92, 94, 96, 98, 100, 102, 104,
         106, 108, 112, 116, 120, 124, 128, 136, 144, 152, 160, 168, 176, 184, 190)
TAPS = (60, 72, 84, 92, 96, 100, 104, 108, 116, 128, 152, 190)
PLANS = tuple((slot, transfer, mode) for slot in SLOTS for transfer in range(3) for mode in range(2)) + tuple(
    (slot, transfer, mode) for slot in TAPS for transfer in (1, 2) for mode in (2, 3)
)
SHORT_PLANS = ((60, 2, 0), (108, 0, 0), (108, 1, 0), (108, 2, 0), (108, 2, 1),
               (108, 2, 2), (108, 2, 3), (168, 2, 0), (190, 2, 0))
HEADER = ("magic version count completed flags stride per_visit code code_bytes live i_first i_last release prime_pc "
          "second_pc branch resume prime second target alias data source local local_tap primer "
          "rsp_start rsp_offer rsp_break line age parked").split()
VI = "control origin h_start v_start width x_scale y_scale".split()
ROW = "visit slots transfer mode flags ri_before ri_after".split()
STATE = "status pc mem dram rd wr".split()
WITNESSES = "busy_polls mi_lo raw_mi mi_hi ack dpc_end dpc_current dpc_status dma_hash guards".split()
CLOCK = (
    "address d_seed entry i_seed target previous beam edge_lo edge_hi release_lo release_hi "
    "open_before open entered entered_after close close_after value cookie negative_lo negative_hi positive_lo positive_hi "
    "cause i_before next_before d_before i_after next_after d_after saved_lo saved_hi"
).split()
LOADS = "second_address second_lo second_hi second_value prime_lo prime_hi prime_value i_missing".split()
HEAD = Struct(f">{len(HEADER) + len(VI)}I")
ENTRY = Struct(f">{len(ROW) + 2 * len(STATE) + len(WITNESSES) + len(CLOCK) + len(LOADS)}I")


def realized_pairs(rows):
    valid = [r for r in rows if r["mode"] < 2 and not r["flags"] and "irq" in r]
    for row in valid:
        for ref in valid:
            if ref["beam"] != row["beam"]:
                continue
            if ref["transfer"] == row["transfer"] and row["mode"] == 0 and ref["mode"] == 1:
                kind = "lw_minus_ori"
            elif row["mode"] == ref["mode"] and ref["transfer"] < row["transfer"]:
                kind = f"{row['transfer_name']}_minus_{ref['transfer_name']}"
            else:
                continue
            release = shared(row["release_from_beam"], ref["release_from_beam"])
            prime = shared(row["prime_opening"], ref["prime_opening"])
            if release is None or prime is None:
                continue
            yield {
                "kind": kind, "mode": row["mode_name"], "transfer": row["transfer_name"],
                "rows": [row["sequence"], ref["sequence"]], "visits": [row["visit"], ref["visit"]],
                "slots": [row["slots"], ref["slots"]],
                "release_overlap": release, "prime_overlap": prime,
                "second_overlap": shared(row["second_opening"], ref["second_opening"]),
                "branch_overlap": shared(row["opening"], ref["opening"]),
                "equal_ri": row["ri_before"] == ref["ri_before"],
                "branch_halves": [row["open_half"], ref["open_half"]],
                "prime_count": row["prime_count"] - ref["prime_count"],
                "second_count": row["second_count"] - ref["second_count"],
                "entry_clocks": (row["entry_clocks"] - ref["entry_clocks"]
                                 if None not in (row["entry_clocks"], ref["entry_clocks"]) else None),
                "busy_polls": row["busy_polls"] - ref["busy_polls"],
                "irq": delta(row["irq"], ref["irq"]),
            }


def decode_row(words):
    offset = len(ROW)
    r = dict(zip(ROW, words[:offset], strict=True))
    for state in ("before", "after"):
        r[state] = dict(zip(STATE, words[offset:offset + len(STATE)], strict=True))
        offset += len(STATE)
    r.update(zip(WITNESSES + CLOCK + LOADS, words[offset:], strict=True))
    return r


def decode(raw):
    mailbox_id = None
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        mailbox_id = header["id"]
        if mailbox_id not in (ID, SHORT_ID) or (header["parameter"], header["status"], header["raw_magic"]) != (0, 0, "TLP1"):
            raise ValueError("expected a TLP1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short TLP1 header")
    fields = HEAD.unpack_from(raw)
    packet = dict(zip(HEADER, fields[:len(HEADER)], strict=True))
    packet["vi"] = dict(zip(VI, fields[len(HEADER):], strict=True))
    version = packet["version"]
    plans, visits = (SHORT_PLANS, 1) if version == 2 else (PLANS, 2)
    if (version not in (1, 2) or mailbox_id not in (None, SHORT_ID if version == 2 else ID) or
            (packet["magic"], packet["stride"], packet["per_visit"], packet["count"]) !=
            (MAGIC, ENTRY.size, len(plans), visits * len(plans))):
        raise ValueError("unexpected TLP1 format")
    if packet["completed"] > packet["count"] or len(raw) != HEAD.size + packet["completed"] * ENTRY.size:
        raise ValueError("TLP1 length disagrees with completed count")
    rows = []
    for index, words in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        visit, arm = divmod(index, len(plans))
        if visit:
            arm = len(plans) - 1 - arm
        r = decode_row(words)
        if (r["visit"], (r["slots"], r["transfer"], r["mode"])) != (visit, plans[arm]):
            raise ValueError(f"unexpected TLP1 reciprocal order at row {index + 1}")
        r.update(sequence=index + 1, transfer_name=TRANSFERS[r["transfer"]], mode_name=MODES[r["mode"]])
        if r["release_hi"]:
            release = (r["release_lo"], r["release_hi"])
            r["release_from_beam"] = interval(*release, r["edge_lo"], r["edge_hi"])
            for label, field in (("prime_opening", "prime_lo"), ("second_opening", "second_lo"),
                                 ("opening", "open"), ("entry_opening", "entered")):
                r[label] = interval(r[field], r[field], *release)
            for label in ("prime", "second"):
                r[label + "_window"] = interval(r[label + "_lo"], r[label + "_hi"], *release)
                r[label + "_count"] = elapsed(r[label + "_hi"], r[label + "_lo"])
            r["prime_issue_after_release_hi"] = elapsed(r["prime_lo"], r["release_hi"])
            if r["cause"] & 0x400:
                r["irq"] = interval(r["negative_lo"] or r["release_lo"], r["positive_hi"], *release)
            timing(r)
        if r["mode_name"] == "cursor":
            r["cursor_bytes"] = (r["prime_value"] - packet["source"]
                                 if r["prime_value"] >= packet["source"] else None)
        if r["mode_name"] == "local":
            r["local_published"] = r["prime_value"] == (0x367e194d ^ (31 * 0x01000101))
        rows.append(r)
    packet.update(rows=rows, matched_openings=list(realized_pairs(rows)), sha256=sha256(raw).hexdigest())
    return packet


def check(packet):
    if packet["flags"] or packet["completed"] != packet["count"] or any(r["flags"] for r in packet["rows"]):
        raise ValueError(f"TLP1 guest result {packet['completed']}/{packet['count']}, flags {packet['flags']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        check(packet)
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
