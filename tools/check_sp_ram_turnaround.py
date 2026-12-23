#!/usr/bin/env python3
"""Decode SRT1 halted-SP installed-RAM timing and matched contrasts."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4s7I")
STATE = struct.Struct(">19I")
ROW = struct.Struct(">19I")
EDGE = struct.Struct(">3I")
STAMP = struct.Struct(">I")
STATE_FIELDS = ("vi_control", "vi_h", "vi_v", "sp_status", "sp_pc", "sp_full", "sp_busy",
                "dp_status", "dp_current", "ai_status", "ai_len", "pi_status", "si_status",
                "ri_mode", "ri_config", "ri_select", "ri_refresh", "mi_irq", "mi_mask")
ISSUERS = ("dmem", "imem")
ROUNDS = (1, 32)
PEERS = ("same", "peer")
GAPS = (0, 1, 4)
ARMS = ("sham", "load", "store", "pair", "stores", "quartet")
VISITS = 2
GROUPS = VISITS * len(ISSUERS) * len(ROUNDS) * len(PEERS) * len(GAPS)
TRACE_COUNT = 9


def count_delta(later, earlier):
    return (later - earlier) & 0xffffffff


def differences(arms, window):
    sham, load, store, pair, stores, quartet = (arms[key][window] for key in ARMS)
    return dict(load=load - sham, store=store - sham, pair=pair - sham,
                quartet=quartet - sham, pair_interaction=pair - store - load + sham,
                quartet_interaction=quartet - stores - load + sham,
                tail_interaction=quartet - pair - stores + store)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] or mailbox["raw_magic"] != "SRT1":
            raise ValueError("expected an SRT1 scope mailbox")
    start = HEADER.size + 2 * STATE.size
    rows_end = start + GROUPS * len(ARMS) * ROW.size
    if len(raw) < rows_end:
        raise ValueError("invalid SRT1 packet size")
    magic, version, stride, completed, flags, data, dmem, imem = HEADER.unpack_from(raw)
    if magic != b"SRT1" or version not in (1, 2, 3, 4, 5, 6) or stride != ROW.size or completed > GROUPS * len(ARMS):
        raise ValueError("invalid SRT1 header")
    traced_gaps = GAPS if version == 6 else GAPS[:2]
    if version <= 3:
        traced_groups = (0, 1, len(ISSUERS) * len(PEERS))[version - 1]
    else:
        traced_groups = len(ISSUERS) * len(PEERS) * len(traced_gaps)
    trace_end = rows_end + VISITS * traced_groups * len(ARMS) * TRACE_COUNT * EDGE.size
    release_bytes = VISITS * traced_groups * len(ARMS) * STAMP.size if version >= 5 else 0
    if len(raw) != trace_end + release_bytes:
        raise ValueError("invalid SRT1 packet size")
    records = ROW.iter_unpack(raw[start:rows_end])
    groups = []
    for visit, issuer, rounds, peer, gap in product(range(VISITS), ISSUERS, ROUNDS, PEERS, GAPS):
        arms = {}
        for arm in ARMS:
            (opened, close, synced, drained, last, mismatch, moved, readback,
             lead, edge_lo, edge_hi, ri, faults, unmatched, *final) = next(records)
            use_edge = not unmatched and bool(ri & 0x10000)
            launch = [count_delta(opened, edge_hi) - lead,
                      count_delta(opened, edge_lo) - lead] if use_edge else None
            arms[arm] = dict(count=[opened, close, synced, drained], loop=count_delta(close, opened),
                             through_sync=count_delta(synced, opened), ordered=count_delta(drained, opened),
                             sync_tail=count_delta(synced, close), read_tail=count_delta(drained, synced),
                             last_load=last, mismatched_bits=mismatch, alu_steps=moved, drain_word=readback,
                             final_words=final, flags=faults, ri_refresh=ri,
                             edge=[edge_lo, edge_hi], lead=lead, launch=launch)
        apertures = [r["launch"] for r in arms.values() if r["launch"] is not None]
        opening = [max(x[0] for x in apertures), min(x[1] for x in apertures)] if len(apertures) == len(arms) else None
        groups.append(dict(visit=visit, issuer=issuer, rounds=rounds, peer=peer, gap=gap,
                           common_opening=opening if opening and opening[0] <= opening[1] else None, arms=arms,
                           differences={window: differences(arms, window)
                                        for window in ("loop", "through_sync", "ordered")}))
    before, after = (dict(zip(STATE_FIELDS, STATE.unpack_from(raw, i), strict=True))
                     for i in (HEADER.size, HEADER.size + STATE.size))
    packet = dict(scope="SRT1", mailbox=mailbox, completed=completed, flags=flags, data=data,
                  code=[dmem, imem], before=before, after=after, groups=groups)
    if traced_groups:
        witnesses = EDGE.iter_unpack(raw[rows_end:trace_end])
        trace = [
            [{arm: [next(witnesses) for _ in range(TRACE_COUNT)] for arm in ARMS}
             for _ in range(traced_groups)]
            for _ in range(VISITS)
        ]
        if version >= 4:
            gap_stride = len(traced_gaps)
            packet["zero_gap_edge_trace"] = [visit[::gap_stride] for visit in trace]
            if version == 6:
                packet["four_gap_edge_trace"] = [visit[2::gap_stride] for visit in trace]
            trace = [visit[1::gap_stride] for visit in trace]
        if version >= 3:
            packet["refined_edge_trace"] = trace
        packet["peer_edge_trace"] = [visit[1 if version >= 3 else 0] for visit in trace]
    if version >= 5:
        releases = STAMP.iter_unpack(raw[trace_end:])
        lookup = {(g["visit"], g["issuer"], g["peer"], g["gap"]): g
                  for g in groups if g["rounds"] == 32 and g["gap"] in traced_gaps}
        for key in product(range(VISITS), ISSUERS, PEERS, traced_gaps):
            for entry in lookup[key]["arms"].values():
                entry["gate_out"], = next(releases)
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--summary", action="store_true", help="Show signed interactions and matched openings")
    args = parser.parse_args()
    results = {str(path): decode(path.read_bytes()) for path in args.packets}
    if not args.summary:
        print(json.dumps(results, indent=2))
        return
    for name, packet in results.items():
        print(f"{name}: {packet['completed']}/{GROUPS * len(ARMS)} arms, flags {packet['flags']:#x}")
        print("Visit / issuer / rounds / load / gap    elapsed pair/full/tail    ordered pair/full/tail    opening")
        for r in packet["groups"]:
            loop, ordered = (r["differences"][window] for window in ("loop", "ordered"))
            keys = ("pair_interaction", "quartet_interaction", "tail_interaction")
            timing = "   ".join("/".join(f"{interval[key]:+d}" for key in keys) for interval in (loop, ordered))
            print(f"{r['visit']} {r['issuer']} {r['rounds']:2d} {r['peer']:4s} {r['gap']}   "
                  f"{timing}   {r['common_opening']}")


if __name__ == "__main__":
    main()
