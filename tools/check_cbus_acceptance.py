#!/usr/bin/env python3
"""Decode CBA1 command witnesses and keep unresolved apertures explicit."""

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
from struct import Struct

from check_dpc_clock_epoch import exact
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s17I")
ROW = Struct(">8B30I")
ROUTES = ("cpu-sp/rsp-dp", "cpu-dp/rsp-sp", "cpu-sp/rsp-sp", "cpu-sp/rsp-dp-read")
TAPS = ("none", "sp", "dp")
PROBES = ("none", "sp", "dp", "mi", "donor")
TAG, EMPTY = 0x6f24, 0x5371


def old_new(row, old, new):
    """Classify only the relevant bit or latch in a single RSP observer visit."""
    seen = {}
    if row["tap"] == "sp":
        if row["route"] != ROUTES[1] and row["clients"] & 1:
            seen["cpu"] = bool(row["observed"] & 0x80)
        if row["route"] in (ROUTES[1], ROUTES[2]) and row["clients"] & 2:
            seen["rsp"] = bool(row["observed"] & 0x100)
    if row["tap"] == "dp" and row["observed"] in (old, new):
        if row["route"] == ROUTES[1] and row["clients"] & 1:
            seen["cpu"] = row["observed"] == new
        if row["route"] == ROUTES[0] and row["clients"] & 2:
            seen["rsp"] = row["observed"] == new
    return seen


def apertures(rows):
    donors = defaultdict(lambda: [[], []])
    taps = defaultdict(lambda: [[], []])
    for row in rows:
        if row["flags"] & ~32:
            continue
        if row["probe"] == "donor" and row["value"] in (EMPTY, TAG):
            populated = int(row["value"] == TAG)
            donors[row["phase"]][populated].append(row["reply_window_cpu_clocks"][populated])
        for issuer, visible in row["seen"].items():
            key = row["route"], row["phase"], row["delay"], row["clients"], issuer
            taps[key][visible].append(row["slot"])

    def bounds(seen):
        left = max(seen[0]) if seen[0] else None
        right = min(seen[1]) if seen[1] else None
        return dict(last_old=left, first_new=right,
                    overlap=left is not None and right is not None and left >= right)

    donor_bounds = {p: bounds(v) for p, v in sorted(donors.items())}
    latch_rows = [dict(route=k[0], phase=k[1], delay=k[2], clients=k[3], issuer=k[4], **bounds(v))
                  for k, v in sorted(taps.items())]
    latch_pairs = defaultdict(dict)
    for latch in latch_rows:
        if latch["clients"] == 3:
            latch_pairs[latch["route"], latch["phase"], latch["delay"]][latch["issuer"]] = latch
    programmed_gaps = []
    for key, pair in sorted(latch_pairs.items()):
        if pair.keys() != {"cpu", "rsp"}:
            continue
        gap = None
        overlap = None
        low = [latch["last_old"] for latch in pair.values()]
        high = [latch["first_new"] for latch in pair.values()]
        if all(value is not None for value in low + high) and max(low) <= min(high):
            overlap = [max(low), min(high)]
        for first, second, sign in (("cpu", "rsp", 1), ("rsp", "cpu", -1)):
            earliest_visible = pair[first]["first_new"]
            latest_hidden = pair[second]["last_old"]
            if (earliest_visible is not None and latest_hidden is not None and earliest_visible < latest_hidden
                    and not pair[first]["overlap"] and not pair[second]["overlap"]):
                gap = sign * (latest_hidden - earliest_visible)
                break
        programmed_gaps.append(dict(route=key[0], phase=key[1], delay=key[2],
                                    signed_visibility_gap_rsp_slots=gap, overlap_rsp_slots=overlap))
    pairs = {(r["route"], r["phase"], r["delay"], r["probe"], r["clients"]): r for r in rows
             if r["tap"] == "none" and r["probe"] != "donor" and not r["flags"] & ~32}
    reply_pairs = []
    signed_offers = {}
    same_register_order = []
    for r in rows:
        if r["clients"] != 3 or r["flags"] & ~32:
            continue
        key = r["route"], r["phase"], r["delay"]
        if key not in signed_offers and (window := donor_bounds.get(r["phase"])) is not None:
            left, right = window["last_old"], window["first_new"]
            if left is not None and right is not None and not window["overlap"]:
                stamp = r["offer_cpu_clocks"]
                signed_offers[key] = [stamp - right, stamp - left]
        if r["route"] == ROUTES[2] and len(r["seen"]) == 2 and r["seen"]["cpu"] != r["seen"]["rsp"]:
            same_register_order.append(dict(phase=r["phase"], delay=r["delay"], slot=r["slot"],
                                            visible="cpu" if r["seen"]["cpu"] else "rsp"))
        if r["tap"] == "none" and r["probe"] != "none":
            solo = pairs.get((*key, r["probe"], 1))
            sham = pairs.get((*key, "none", 3))
            reply_pairs.append(dict(route=r["route"], phase=r["phase"], delay=r["delay"], probe=r["probe"],
                                    minus_sham=r["reply_clocks"] - sham["reply_clocks"] if sham else None,
                                    minus_solo=r["reply_clocks"] - solo["reply_clocks"] if solo else None,
                                    same_solo_opening=(r["reply_window_cpu_clocks"][0] ==
                                                       solo["reply_window_cpu_clocks"][0]) if solo else None))
    return dict(donor_cpu_clocks=donor_bounds, latch_rsp_slots=latch_rows,
                programmed_visibility_gaps=programmed_gaps,
                cpu_offer_minus_donor=[dict(route=k[0], phase=k[1], delay=k[2], cpu_clocks=v)
                                       for k, v in sorted(signed_offers.items())],
                same_register_order=same_register_order, reply_pairs=reply_pairs)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated CBA1 header")
    magic, version, profile, complete, planned, flags, stride, origin, *setup = HEADER.unpack_from(data)
    if (magic != b"CBA1" or version != 1 or profile not in (0, 1, 2) or stride != ROW.size
            or complete > planned or len(data) != HEADER.size + complete * stride):
        raise ValueError("Invalid CBA1 packet")
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4022, 0, profile):
        raise ValueError("Incorrect CBA1 mailbox selection")

    code, release_pc, offer_pc, reply_pc, rsp_entry, rsp_offer, old, new, elapsed, vi = setup
    rows = []
    for r in ROW.iter_unpack(data[HEADER.size:]):
        route, phase, delay, clients, tap, slot, probe, lag = r[:8]
        w = r[8:]
        release, offer, reply, close = w[4:7], w[8:11], w[11:14], w[14:17]
        row = dict(route=ROUTES[route], phase=phase, delay=delay, clients=clients, tap=TAPS[tap], slot=slot,
                   probe=PROBES[probe], lag=lag, flags=w[0], bank=w[1:3], ri=w[3], release=release,
                   released=w[7], offer=offer, reply=reply, close=close, value=w[17], irq=w[18:20],
                   sp=w[20], dp=w[21], start=w[22], end=w[23], current=w[24], mi=w[25], observed=w[26],
                   returned=w[27], donor=w[28], final_ri=w[29])
        cycles = exact(reply, 2, close)
        row["reply_clocks"] = cycles
        row["offer_cpu_clocks"] = exact(release, 2, offer, 2) + 3
        row["reply_window_cpu_clocks"] = [exact(release, 2, reply, 2) + 3, exact(release, 2, close)]
        row["seen"] = old_new(row, old, new)
        rows.append(row)
    return dict(sha256=hashlib.sha256(data).hexdigest(), profile=profile, expected=planned, complete=complete,
                flags=flags, origin=origin, code=code, release_pc=release_pc, offer_pc=offer_pc, reply_pc=reply_pc,
                rsp_entry=rsp_entry, rsp_offer=rsp_offer, old=old, new=new, elapsed_count=elapsed, vi=vi,
                rows=rows, apertures=apertures(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest packet")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f"CBA1 {packet['complete']}/{packet['expected']} visits, guest flags {packet['flags']:#x}")
    if args.check and (packet['complete'] != packet['expected'] or packet['flags'] or
                       any(row['flags'] for row in packet['rows'])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
