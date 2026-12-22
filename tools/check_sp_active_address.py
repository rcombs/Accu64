#!/usr/bin/env python3
"""Decode the CPU-issued SAR1 SP DMA address-retention scope."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import ERRORS, decode as decode_mailbox


TEST_ID = 2525
HEADER = struct.Struct(">25I")
ROW = struct.Struct(">56I")
MODES = ("compact", "spread", "late-length", "drained")


def snapshot(words):
    lo, status, dram, mem, hi = words
    return dict(bracket=[lo, hi], status=status, dram=dram, mem=mem)


def decode(data):
    mailbox = None
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != TEST_ID or mailbox["status"]:
            raise ValueError(ERRORS.get(mailbox["status"], "expected a #2525 mailbox"))
    if len(data) < HEADER.size:
        raise ValueError("truncated SAR1 header")
    (magic, version, parameter, count, expected, stride, flags, code, primary_pc,
     compact_pc, mem_pc, dram_pc, length_pc, first_local, first_ram, first_bytes,
     next_local, next_ram, next_bytes, guard_lo, guard_hi, control, horizontal,
     vertical, initial_ri) = HEADER.unpack_from(data)
    if (magic != 0x53415231 or version != 1 or stride != ROW.size
            or len(data) != HEADER.size + count * stride or count > expected
            or (mailbox and mailbox["parameter"] != parameter)):
        raise ValueError("inconsistent SAR1 header or mailbox")

    rows = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        (visit, mode, bad, ri_before, ri_after, drain_lo, drain_hi, mi,
         status, dram, mem, rd_len, wr_len, ram_errors, first_wrong, wrong_word,
         local_errors, next_tag_addr, *raw) = words
        if visit > 1 or mode >= len(MODES):
            raise ValueError("invalid SAR1 visit or treatment")
        trace_mode, done, start_lo, start_hi = raw[8:12]
        before = [snapshot(raw[i:i + 5]) for i in (12, 17, 22)]
        after = snapshot(raw[27:32])
        issue = [raw[i:i + 2] for i in (32, 34, 36)]
        if mode == 0:
            before = before[:1]
            issue = issue[:1]  # One bracket covers the three adjacent stores.
        rows.append(dict(
            visit=visit, mode=MODES[mode], flags=bad, ri=[ri_before, ri_after],
            drain_call=[drain_lo, drain_hi], mi=mi,
            terminal=dict(status=status, dram=dram, mem=mem, rd_len=rd_len, wr_len=wr_len),
            ram_errors=ram_errors, first_wrong=first_wrong, wrong_word=wrong_word,
            local_errors=local_errors, next_tag_addr=next_tag_addr, intended=raw[:4],
            after_primary=raw[4:8], trace_mode=trace_mode, done=done,
            launch=[start_lo, start_hi], before=before, after=after, issue=issue,
        ))
    return dict(
        version=version, parameter=parameter, count=count, expected=expected, flags=flags,
        code=code, pcs=dict(primary=primary_pc, compact=compact_pc, mem=mem_pc,
                            dram=dram_pc, length=length_pc),
        primary=[first_local, first_ram, first_bytes], successor=[next_local, next_ram, next_bytes],
        guard=[guard_lo, guard_hi], vi=[control, horizontal, vertical], initial_ri=initial_ri,
        rows=rows,
    )


def age(stamp, origin):
    return (stamp - origin) & 0xffffffff


def summary(packet):
    print(f"SAR1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        origin = row["launch"][1]
        observed = [
            f"{s['status']:03x}/{s['dram']:06x}/{s['mem']:04x}"
            for s in (*row["before"], row["after"])
        ]
        stamps = [(age(lo, origin), age(hi, origin)) for lo, hi in row["issue"]]
        payload = "/".join(f"{word:08x}" for word in row["intended"])
        print(f"{row['visit']} {row['mode']:11} offers {stamps} "
              f"status/DRAM/MEM {' '.join(observed)} flags {row['flags']:#x} "
              f"tag at {row['next_tag_addr']:06x} intended {payload}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except ValueError as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        summary(packet)
    return int(bool(packet["flags"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
