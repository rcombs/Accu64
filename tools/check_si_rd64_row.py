#!/usr/bin/env python3
"""Decode #559 RDR1 RAM row primers and dependent CPU load openings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">16I")
BRIDGE = Struct(">26I")
ROW = Struct(">143I")
FIXED = Struct(">14I")
HISTORY_BYTES = 6144
HISTORY_BASE = 31 * 48 - 2
FIXED_SCOPE = 0x150
TEST_ID = 559
CUTS = dict(zip(range(0x138, 0x149, 4), (10842, 10843, 10844, 10845, 10850)))
CUTS[FIXED_SCOPE] = 10850
PRIMERS = ("terminal", "sham", "destination", "conflict", "remote")


def decode(raw):
    raw = unwrap(raw, TEST_ID)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST_ID, "RDR1"):
            raise ValueError("Expected a #559 RDR1 mailbox")
        if mailbox["parameter"] not in CUTS:
            raise ValueError("Unknown RDR1 selector")

    header_size = HEADER.size + BRIDGE.size
    if len(raw) < header_size:
        raise ValueError("Truncated RDR1 header")
    names = (
        "magic version stride expected complete flags elapsed code rd_pc load_pc "
        "poll_pc source destination video remote conflict"
    )
    packet = dict(zip(names.split(), HEADER.unpack_from(raw)))
    layouts = {2: (ROW.size, 18), 3: (ROW.size + FIXED.size + HISTORY_BYTES, 8)}
    fixed = packet["version"] == 3
    stride = packet["stride"]
    if (packet["magic"] != 0x52445231 or
            layouts.get(packet["version"]) != (stride, packet["expected"]) or
            packet["complete"] > packet["expected"] or
            len(raw) != header_size + packet["complete"] * stride):
        raise ValueError("Unrecognized RDR1 packet layout")
    if mailbox and (mailbox["parameter"] == FIXED_SCOPE) != fixed:
        raise ValueError("RDR1 layout disagrees with the mailbox selector")

    bridge = BRIDGE.unpack_from(raw, HEADER.size)
    packet.update(mailbox=mailbox, bridge=bridge, rows=[])
    for offset in range(header_size, len(raw), stride):
        words = ROW.unpack_from(raw, offset)
        names = "age reverse steered observe flags fault origin before_status before_mi after_status after_mi"
        row = dict(zip(names.split(), words[:11]))
        t = words[11:103]
        primer, guard, quiet, horizontal = words[119:123]
        if primer >= len(PRIMERS):
            raise ValueError("Unrecognized RDR1 primer")
        aux = words[127:]
        load_at, primer_address, origin, fallback = aux[:4]
        if mailbox and load_at and load_at != CUTS[mailbox["parameter"]] - (96 if quiet else 0):
            raise ValueError("RDR1 opening disagrees with mailbox selector")
        row.update(primer=PRIMERS[primer], guard=bool(guard), primer_address=primer_address,
                   quiet=bool(quiet), horizontal=horizontal, address=t[2], target=t[0], alternate=t[1], opening=t[6:9], reference=t[9:12], offer=t[12:15],
                   steps=t[15], history_mask=t[16] & 0xfffffff, ri=t[17:20], pause=t[20:22],
                   busy=t[22:24], irq=t[24:26], ack=t[30:34], first_poll=t[34], cursor=t[35],
                   load_open=t[36:39], load_close=t[39:42], value=t[42], sentinel=t[3], payload=t[4],
                   history=t[43:75], recovery=[t[i:i+3] for i in range(75, 90, 3)],
                   resumed_ri=t[90], packet=words[103:119], upload_ack=words[123:127],
                   load_at=load_at, fallback=bool(fallback), prime_open=aux[4:7], prime_close=aux[7:10],
                   prime_value=aux[10], bank=aux[11:13], expired_steps=aux[13], expired_mask=aux[14],
                   marker=aux[15])
        offer = row["offer"]
        if offer[0]:
            phase = (2 * delta(offer[0], origin) + half(offer)) % 6
            row.update(offer_dpc=phase, store_si=(phase + 7 - bridge[4]) % 3,
                       offer_clock=clocks(row["reference"], 0, offer, 0),
                       busy_from_offer=[delta(x, offer[0]) for x in row["busy"]],
                       irq_from_offer=[delta(x, offer[0]) for x in row["irq"]],
                       recovery_from_guard=[clocks(row["reference"], 0, tap, 0) for tap in row["recovery"]])
        if row["load_open"][0]:
            row.update(open_clock=clocks(offer, 0, row["load_open"], 0),
                       close_clock=clocks(offer, 0, row["load_close"], 0),
                       prime_latency=clocks(row["prime_open"], 0, row["prime_close"], 0) - 7)
        if fixed:
            start = offset + ROW.size
            fields = FIXED.unpack_from(raw, start)
            intervals = raw[start + FIXED.size:start + stride]
            steps = row["expired_steps"] if row["fallback"] else row["steps"]
            if steps > HISTORY_BYTES:
                raise ValueError("Invalid RDR1 acquisition length")
            row.update(bank_requested=fields[6], bank_anchor=fields[:2], bank_after=fields[2:4],
                       bank_period_q16=fields[4:6], acquisition_first=fields[7], bank_direct=bool(fields[13]),
                       offer_return=fields[8:11], acquisition_intervals=[HISTORY_BASE + x for x in intervals[:steps]])
            if fields[8]:
                row["offer_return_clock"] = clocks(offer, 0, row["offer_return"], 0)
        packet["rows"].append(row)
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require all visits and a clean guest grade")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.json:
        print(json.dumps(p, indent=2))
    else:
        print(f"RDR1 {p['complete']}/{p['expected']}, flags {p['flags']:#x}, "
              f"RD {p['rd_pc']:#010x}, LW {p['load_pc']:#010x}, poll {p['poll_pc']:#010x}")
        for r in p["rows"]:
            if r["primer"] == "remote":
                observer = "quiet" if r["quiet"] else "collision"
            else:
                observer = "guard" if r["guard"] else "target"
            if r["primer"] == "terminal":
                observer = "none"
            if p["version"] == 3:
                method = "edge" if r["bank_direct"] else "projected"
                order = f"{method} BANK {r['bank_requested']}, store return {r.get('offer_return_clock')}"
            else:
                order = f"order {r['reverse']}"
            print(f"{order} {r['primer']}/{observer}, "
                  f"history {'ordinary' if r['fallback'] else 'steered'} "
                  f"{r['expired_steps'] or r['steps']}, "
                  f"DPC/SI {r.get('offer_dpc')}/{r.get('store_si')}, "
                  f"open/close {r.get('open_clock')}/{r.get('close_clock')}, "
                  f"primer {r.get('prime_latency')} CPU clocks, value {r['value']:#010x}, "
                  f"flags {r['flags']:#x}, worker {r['fault']}")
    return bool(args.check and (p["flags"] or p["complete"] != p["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
