#!/usr/bin/env python3
"""Decode the CBO1 command-order and disjoint-register witnesses."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_cbus_acceptance import HEADER, TAPS
from check_dpc_clock_epoch import exact
from scope_mailbox import decode as decode_mailbox

ROW = Struct(">8B44I")
SHAPES = ("clear/0", "clear/1", "set/0", "set/1", "cpu-mem/rsp-dram",
          "cpu-dram/rsp-mem", "cpu-sp/rsp-dp", "cpu-dp/rsp-sp")
OUTCOMES = ("unavailable", "cpu-last", "rsp-last", "cpu-tag-only", "rsp-tag-only", "no-tags")
IDLE, RSP, BOTH, DONOR = 0, 2, 3, 4
NONE, MI, MEM, DRAM, DONOR_READ = range(5)
EMPTY, TAG = 0x5371, 0x6f24
SIG_CPU, SIG_RSP, CONFLICT = 0x80, 0x100, 0x200
VISITS = 1410


def decode_row(words, version):
    shape, phase, delay, clients, tap, slot, probe, lag = words[:8]
    flags, outcome, *w = words[8:]
    release, offer, issue, close = w[3:6], w[7:10], w[10:13], w[13:16]
    row = dict(shape=shape, route=SHAPES[shape], phase=phase, delay=delay, clients=clients,
               tap=TAPS[tap], slot=slot, probe=probe, lag=lag, flags=flags, outcome=outcome,
               bank=w[:2], ri=w[2], release=release, released=w[6], offer=offer, issue=issue, close=close,
               value=w[16], irq=w[17:19], cpu_done=w[19:21], sp=w[21], dp=w[22], start=w[23],
               end=w[24], current=w[25], mi=w[26], sp_pc=w[27], dma=w[28], observed=w[29],
               rsp_done=w[30], final_ri=w[31], before=w[32:34], cursor=w[34:36],
               verified=w[36:38], payload=[w[38:40], w[40:42]])
    if not flags & 3:
        half = ((release[1] - release[0]) & 0xffffffff) - 1
        row["offer_clocks"] = exact(release, 2, offer, 2) + 3
        row["reply"] = [exact(release, 2, issue, 2) + 3, exact(release, 2, close)]
        row["reply_clocks"] = exact(issue, 2, close)
        for field in ("irq", "cpu_done"):
            a, b = (2 * ((c - release[2]) & 0xffffffff) - half for c in row[field])
            row[field + "_window"] = [a, b + 1]
        if version >= 2 and shape in (4, 5):
            drained = row.pop("observed")
            row["verify_drained"] = drained
            if not flags & 4:
                upper = 2 * ((drained - release[2]) & 0xffffffff) - half + 1
                row["cpu_address_acceptance"] = [row["offer_clocks"], upper] if outcome & 1 else None
                row["rsp_address_acceptance"] = dict(from_offer_slot=64, by_cpu_clock=upper) if outcome & 2 else None
        if shape < 4 and clients != DONOR:
            row["resolution"] = OUTCOMES[outcome]
            row["conflict"] = int(bool(row["sp"] & CONFLICT))
    return row


def key(row):
    return row["shape"], row["phase"], row["delay"]


def compare(rows, next_end):
    usable = [r for r in rows if "reply" in r]
    dry = {(*key(r), r["clients"]): r for r in usable if r["tap"] == "none" and r["probe"] == NONE}
    reads = {(*key(r), r["clients"], r["probe"]): r for r in usable if r["probe"] in (MI, MEM, DRAM)}
    outcomes, replies, perturbations = [], [], []
    taps = defaultdict(dict)
    donors = defaultdict(lambda: [[], []])
    for r in usable:
        shape, phase, delay = key(r)
        if (shape in (0, 2) and r["clients"] == BOTH and r["tap"] == "none" and r["probe"] == NONE
                and (other := dry.get((shape + 1, phase, delay, BOTH)))):
            bits = [r["conflict"], other["conflict"]]
            resolutions = [r["resolution"], other["resolution"]]
            if all(n in ("cpu-last", "rsp-last") for n in resolutions):
                if bits[0] == bits[1]:
                    result = resolutions[0]
                else:
                    result = "initial-retained" if bits[0] == 0 else "initial-inverted"
            else:
                result = "incomplete-tags"
            outcomes.append(dict(phase=phase, delay=delay, cpu_sets=shape == 2, final_bits=bits,
                                 tagged_resolutions=resolutions, result=result, offer_clocks=r["offer_clocks"]))
        if r["probe"] == DONOR_READ and r["value"] in (EMPTY, TAG):
            available = int(r["value"] == TAG)
            donors[phase][available].append(r["reply"][available])
        if r["tap"] in ("sp", "dp"):
            if shape == 0:
                seen = {"cpu": bool(r["observed"] & SIG_CPU), "rsp": bool(r["observed"] & SIG_RSP)}
            else:
                issuer = "cpu" if (r["tap"] == "sp") == (shape == 6) else "rsp"
                seen = {issuer: bool(r["observed"] & (SIG_CPU if issuer == "cpu" else SIG_RSP))
                        if r["tap"] == "sp" else r["observed"] == next_end}
            for issuer, visible in seen.items():
                taps[key(r)][issuer, r["slot"]] = visible
        if r["tap"] != "none" or r["probe"] in (MI, MEM, DRAM):
            control = dry.get((*key(r), r["clients"]))
            if control:
                perturbations.append(dict(shape=shape, phase=phase, delay=delay, slot=r["slot"],
                                          tap=r["tap"], probe=r["probe"], offer_shift=r["offer_clocks"] - control["offer_clocks"],
                                          terminal_shift=[a - b for a, b in zip(r["irq_window"], control["irq_window"])],
                                          same_terminal_effects=r["sp"] == control["sp"] and r["end"] == control["end"]
                                          and r["outcome"] == control["outcome"]))
        if r["probe"] in (MI, MEM, DRAM) and r["clients"] == RSP:
            solo = reads.get((*key(r), IDLE, r["probe"]))
            if solo:
                replies.append(dict(shape=shape, phase=phase, delay=delay, probe=r["probe"],
                                    same_opening=r["reply"][0] == solo["reply"][0],
                                    same_cursor=r["before"] == solo["before"],
                                    same_value=r["value"] == solo["value"],
                                    minus_idle=r["reply_clocks"] - solo["reply_clocks"]))
    visibility = []
    for (shape, phase, delay), seen in sorted(taps.items()):
        bounds = []
        for issuer in ("cpu", "rsp"):
            before = [slot for (who, slot), value in seen.items() if who == issuer and not value]
            after = [slot for (who, slot), value in seen.items() if who == issuer and value]
            bounds.append([max(before, default=None), min(after, default=None)])
        (cpu_old, cpu_new), (rsp_old, rsp_new) = bounds
        gap = None
        if cpu_new is not None and rsp_old is not None and cpu_new < rsp_old:
            gap = rsp_old - cpu_new
        if rsp_new is not None and cpu_old is not None and rsp_new < cpu_old:
            gap = rsp_new - cpu_old
        visibility.append(dict(shape=shape, phase=phase, delay=delay, cpu_slots=bounds[0], rsp_slots=bounds[1],
                               signed_separation_slots=gap))
    return dict(same_register=outcomes, independent_taps=visibility, observer_effects=perturbations,
                donor_windows={phase: [max(a, default=None), min(b, default=None)]
                               for phase, (a, b) in sorted(donors.items())},
                matched_cpu_reads=replies)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated CBO1 header")
    magic, version, profile, complete, planned, flags, stride, origin, *setup = HEADER.unpack_from(data)
    if (magic != b"CBO1" or version not in (1, 2) or profile not in (3, 4) or stride != ROW.size
            or complete > planned or len(data) != HEADER.size + complete * stride):
        raise ValueError("Invalid CBO1 packet")
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4022, 0, profile):
        raise ValueError("Incorrect CBO1 mailbox selection")
    code, release, offer, reply, rsp_entry, rsp_offer, old, next_end, elapsed, vi = setup
    rows = [decode_row(w, version) for w in ROW.iter_unpack(data[HEADER.size:])]
    return dict(version=version, profile=profile, expected=planned, complete=complete, flags=flags, origin=origin,
                code=code, release_pc=release, offer_pc=offer, reply_pc=reply, rsp_entry=rsp_entry,
                rsp_offer=rsp_offer, elapsed_count=elapsed, vi=vi, rows=rows, contrast=compare(rows, next_end))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest packet")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f"CBO1 {packet['complete']}/{packet['expected']} visits, guest flags {packet['flags']:#x}")
    return int(args.check and (packet["complete"] != VISITS or packet["expected"] != VISITS or
                               packet["flags"] or any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
