#!/usr/bin/env python3
"""Decode an Accu64 MRP1 packet and compare the reciprocal controls."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">4s17I")
ROW = struct.Struct(">29I")
SAMPLE = struct.Struct(">6I")
PEERS = ("SP DMA", "PI DMA", "RDP fill")
TARGETS = ("Cause", "MI_VERSION", "MI_INTR", "MI_INTR_MASK", "same port", "other port")
PROBES = (7, 96, 32)
IP2 = 0x400
STRIDE = ROW.size + max(PROBES) * SAMPLE.size


def elapsed(start, end):
    return (end - start) & 0xffffffff


def extent(values):
    return [min(values), max(values)] if values else None


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete MRP1 header")
    (magic, version, profile, count, flags, stride, period, pc, source, dest, commands, ticks,
     setup, ai_len, ai_status, si_status, ri, dp_entry) = HEADER.unpack_from(raw)
    if (magic, version, stride, period) != (b"MRP1", 1, STRIDE, 27) or len(raw) != HEADER.size + count * stride:
        raise ValueError("unsupported MRP1 format or packet length")

    rows = []
    by_cell = {}
    for i in range(count):
        offset = HEADER.size + i * stride
        (peer, target, errors, ri_after, mi_before, mi_after, status, terminal, ack_mi, ack_cause,
         mismatches, completion_lo, completion_hi, address, offer, value, _, phase, probes, parked,
         edge_lo, edge_hi, ri_before, offer_lo, offer_hi, _, _, _, _) = ROW.unpack_from(raw, offset)
        if (peer >= len(PEERS) or target >= len(TARGETS) or parked > 1 or
                probes not in (0, PROBES[peer]) or (not errors and not probes)):
            raise ValueError(f"invalid MRP1 row {i}")
        samples = []
        preceding_open = None
        for n in range(probes):
            start = offset + ROW.size + n * SAMPLE.size
            opened, closed, register, cause_lo, cause_hi, cause = SAMPLE.unpack_from(raw, start)
            samples.append(dict(age=elapsed(offer_lo, opened), read_counts=elapsed(opened, closed),
                                spacing=None if n == 0 else elapsed(preceding_open, opened),
                                cause_age=[elapsed(offer_lo, cause_lo), elapsed(offer_lo, cause_hi)],
                                value=register, cause=cause))
            preceding_open = opened
        row = dict(peer=PEERS[peer], target=TARGETS[target], phase=phase, parked=bool(parked), flags=errors,
                   address=address, offer=[offer, value], ri=[ri_before, ri_after], pending=[mi_before, mi_after, ack_mi],
                   status=status, terminal=terminal, ack_cause=ack_cause, data_mismatches=mismatches,
                   launch_phase=[elapsed(edge_hi, offer_lo), elapsed(edge_lo, offer_hi)],
                   completion=[completion_lo, completion_hi] if completion_hi else None,
                   actual_spacing=extent([s["spacing"] for s in samples[1:]]), samples=samples)
        rows.append(row)
        if probes:
            key = peer, phase, target, parked
            if key in by_cell:
                raise ValueError(f"duplicate MRP1 row {i}")
            by_cell[key] = row

    comparisons = []
    for (peer, phase, target, parked), row in by_cell.items():
        if parked or row["flags"]:
            continue
        sham = by_cell.get((peer, phase, 0, 0))
        idle = by_cell.get((peer, phase, target, 1))
        if sham is None or idle is None or sham["flags"] or idle["flags"]:
            continue
        lower, upper = row["completion"]
        sham_lo, sham_hi = sham["completion"]
        live = [(s, p) for s, p in zip(row["samples"], idle["samples"]) if not (s["cause"] & IP2)]
        comparisons.append(dict(peer=row["peer"], phase=phase, target=row["target"],
                                completion_delta=[lower - sham_hi, upper - sham_lo],
                                probe_age_delta_vs_sham=extent([
                                    s["age"] - c["age"] for s, c in zip(row["samples"], sham["samples"])]),
                                pre_ip2_read_delta_vs_parked=extent([
                                    s["read_counts"] - p["read_counts"] for s, p in live]),
                                pre_ip2_age_delta_vs_parked=extent([s["age"] - p["age"] for s, p in live])))
    return dict(profile=profile, flags=flags, period=period, read_pc=pc, source=source, destination=dest,
                commands=commands, elapsed=ticks, setup=setup,
                entry=dict(ai_length=ai_len, ai_status=ai_status, si_status=si_status, ri=ri, dp_entry=dp_entry),
                rows=rows, comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
