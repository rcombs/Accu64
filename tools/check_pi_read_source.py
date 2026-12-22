#!/usr/bin/env python3
"""Decode PRC1 PI source contention, including separate raw IRQ visits."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import ERRORS, decode as decode_mailbox


TEST_ID = 2524
HEADER = struct.Struct(">27I")
ROW = struct.Struct(">34I")
SITES = ("same-page", "other-page", "other-region")
MODES = ("sham", "rd-len", "wr-len")


def elapsed(end, start):
    return (end - start) & 0xffffffff


def decode(data):
    mailbox = None
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != TEST_ID or mailbox["status"]:
            raise ValueError(ERRORS.get(mailbox["status"], "expected a passing #2524 mailbox"))
    if len(data) < HEADER.size:
        raise ValueError("truncated PRC1 header")
    (magic, version, parameter, count, expected, stride, flags, code, offer_pc, load_pc,
     cpu, same, other, remote, sink, rom, initial_ri, final_ri, control, hstart, vstart,
     rom_first, rom_last, saved_first, saved_last, restored_first, restored_last) = HEADER.unpack_from(data)
    if (magic != 0x50524331 or version != 1 or stride != ROW.size
            or len(data) != HEADER.size + count * stride or count > expected
            or (mailbox and mailbox["parameter"] != parameter)):
        raise ValueError("inconsistent PRC1 header or mailbox")

    rows = []
    for row in ROW.iter_unpack(data[HEADER.size:]):
        (visit, site, mode, delay, irq_only, bad, clocks, status, mi, dram,
         cart, ri_before, ri_after, pad, phase, trace_irq, edge_lo, edge_hi,
         *raw) = row
        if site >= len(SITES) or mode >= len(MODES) or visit > 1:
            raise ValueError("invalid PRC1 visit or treatment")
        offer, tap = raw[:4], raw[4:10]
        last_negative, first_positive, pending, word, prime, done = raw[10:]
        opening = None
        halves = None
        irq_age = None
        if done and not irq_only:
            opening = (elapsed(tap[2], offer[3]), elapsed(tap[2], offer[2]))
            halves = (elapsed(tap[1], tap[0]) - 1, elapsed(tap[4], tap[3]) - 1)
        if done and irq_only and pending & 0x10:
            lower = elapsed(last_negative, offer[3])
            upper = elapsed(first_positive, offer[2])
            irq_age = (lower if lower <= upper else 0, upper)
        rows.append(dict(
            visit=visit, site=SITES[site], mode=MODES[mode], delay_cpu=delay,
            irq_only=bool(irq_only), flags=bad, clocks=clocks, status=status, mi=mi,
            dram=dram, cart=cart, ri_before=ri_before, ri_after=ri_after,
            pad_pc=pad, phase=phase, trace_irq_only=trace_irq, edge=[edge_lo, edge_hi],
            offer=offer, tap=tap, tap_halves=halves, opening_from_offer=opening,
            irq_raw=[last_negative, first_positive], irq_age=irq_age,
            pending=pending, word=word, prime=prime, done=done,
        ))
    return dict(
        version=version, parameter=parameter, count=count, expected=expected, flags=flags,
        code=code, offer_pc=offer_pc, load_pc=load_pc, cpu=cpu, sources=[same, other, remote],
        sink=sink, rom=rom, initial_ri=initial_ri, final_ri=final_ri, control=control,
        h_start=hstart, v_start=vstart, rom_words=[rom_first, rom_last],
        saved_dmem=[saved_first, saved_last], restored_dmem=[restored_first, restored_last], rows=rows,
    )


def matched(packet):
    groups = {}
    for row in packet["rows"]:
        key = row["visit"], row["site"], row["delay_cpu"], row["irq_only"]
        group = groups.setdefault(key, {})
        if row["mode"] in group:
            raise ValueError("duplicate PRC1 treatment")
        group[row["mode"]] = row
    for (visit, site, delay, irq_only), group in sorted(groups.items()):
        result = dict(visit=visit, site=site, delay_cpu=delay, irq_only=irq_only)
        result["arms"] = group
        if len(group) == len(MODES) and not irq_only:
            result["rd_minus_sham_cpu"] = group["rd-len"]["clocks"] - group["sham"]["clocks"]
            result["wr_minus_sham_cpu"] = group["wr-len"]["clocks"] - group["sham"]["clocks"]
        yield result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
        pairs = list(matched(packet))
    except ValueError as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(f"PRC1 {packet['count']}/{packet['expected']} visits, flags 0x{packet['flags']:x}")
        for pair in pairs:
            head = f"{pair['visit']} {pair['site']:12} {pair['delay_cpu']:3}"
            arms = pair["arms"]
            if pair["irq_only"]:
                detail = " ".join(f"{k} IRQ={v['irq_age']}" for k, v in arms.items())
            else:
                detail = " ".join(f"{k}={v['clocks']}" for k, v in arms.items())
                if "rd_minus_sham_cpu" in pair:
                    detail += f" signed RD={pair['rd_minus_sham_cpu']:+} WR={pair['wr_minus_sham_cpu']:+}"
            flags = " ".join(f"{k}=0x{v['flags']:x}" for k, v in arms.items() if v["flags"])
            print(f"{head} {detail}" + (f" flags {flags}" if flags else ""))
    return int(bool(packet["flags"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
