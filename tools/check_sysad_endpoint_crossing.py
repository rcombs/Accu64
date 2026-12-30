#!/usr/bin/env python3
"""Decode #4061 SWE1 and compare posted-store and independent-read cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s35I")
ROW = Struct(">6BH19I")
SCOUT_ROW = Struct(">6BH18I")
ROUTES = ("pif", "vi_width", "sp_pc", "dmem", "rdram", "pif_dmem", "dmem_pif")
MODES = ("idle", "posted", "drained")
CUTS = ("before_load", "return", "dependent_use")
PORTS = ("mi_version", "dpc_clock", "vi_width", "dmem", "rdram")
GAPS = (*range(13), 64, 2)
FORWARD, REVERSE = 0x0F, 0x10
EXPECTED = 3078


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SWE1 header")
    fields = HEADER.unpack_from(data)
    magic, version, stride, count, flags, profile, origin, store, elapsed = fields[:9]
    layout = {1: SCOUT_ROW, 2: ROW}.get(version)
    if (magic != b"SWE1" or not layout or stride != layout.size or profile not in (FORWARD, REVERSE)
            or count > EXPECTED or len(data) != HEADER.size + count * stride):
        raise ValueError("Invalid SWE1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (4061, profile, "SWE1"):
        raise ValueError("Mailbox selection disagrees with SWE1")

    rows = []
    seen = set()
    for route, gap, mode, cut, port, phase, row_flags, *words in layout.iter_unpack(data[HEADER.size:]):
        key = route, gap, mode, cut, port, phase
        if (route >= len(ROUTES) or gap >= len(GAPS) or mode >= len(MODES) or cut >= len(CUTS)
                or port >= len(PORTS) or phase >= 6 or key in seen):
            raise ValueError(f"Invalid SWE1 visitor {key}")
        seen.add(key)
        bank = words[:4]
        stamps = words[4:10]
        half = stamps[1] - stamps[0] - 1
        close_half = stamps[4] - stamps[3] - 1
        clocks = 2 * ((stamps[3] - stamps[0]) & 0xffffffff) + close_half - half
        if not row_flags and (half not in (0, 1) or close_half not in (0, 1)
                              or (2 * ((stamps[0] - origin) & 0xffffffff) + half) % 6 != phase):
            raise ValueError(f"Invalid SWE1 phase at visitor {key}")
        value, dependent, readback = words[10:13]
        dpc_before = words[13] if version == 2 else None
        rows.append(dict(route=ROUTES[route], gap=GAPS[gap], timer=gap == len(GAPS) - 1,
                         mode=MODES[mode], cut=CUTS[cut], port=PORTS[port], phase=phase,
                         flags=row_flags, clocks=clocks, count=stamps, halves=(half, close_half),
                         bank=bank, bank_age=tuple((stamps[0] - b) & 0xffffffff for b in bank[1::-1]),
                         value=value, dependent=dependent, readback=readback, dpc_before=dpc_before,
                         si=words[-5:-1], mi=words[-1]))
    return dict(version=version, profile=profile, flags=flags, count=count, origin=origin, store_pc=store, elapsed=elapsed,
                saved_pif=fields[9:25], saved_dmem=fields[25:28], saved_ram=fields[28:31],
                sp_status=fields[31], sp_pc=fields[32], si_mask=fields[33], pending=fields[34], error=fields[35],
                mailbox=mailbox, rows=rows)


def timings(packet):
    keys = ("route", "gap", "timer", "mode", "cut", "port", "phase")
    rows = {tuple(r[k] for k in keys): r for r in packet["rows"] if not r["flags"]}
    result = []
    for key, active in rows.items():
        route, gap, timer, mode, cut, port, phase = key
        if mode == "idle" or cut == "before_load":
            continue
        idle_route = route if port in ("dmem", "rdram") else "pif"
        idle = rows.get((idle_route, gap, timer, "idle", cut, port, phase))
        if idle is None:
            continue
        use = [active, idle]
        total = active["clocks"] - idle["clocks"]
        paired = dict(route=route, gap=gap, timer=timer, mode=mode, cut=cut, port=port, phase=phase,
                      total_delta=total)
        before = rows.get((route, gap, timer, mode, "before_load", "mi_version", phase))
        baseline = rows.get(("pif", gap, timer, "idle", "before_load", "mi_version", phase))
        if before and baseline:
            use.extend((before, baseline))
            shift = before["clocks"] - baseline["clocks"]
            paired["before_load_delta"] = shift
            paired["after_prefix_delta"] = total - shift
            arrival_idle = rows.get((idle_route, gap, timer, "idle", cut, port, (phase + shift) % 6))
            if arrival_idle:
                use.append(arrival_idle)
                paired["arrival_matched_delta"] = active["clocks"] - shift - arrival_idle["clocks"]
        paired["bank_match"] = (
            len({r["bank"][2] for r in use}) == 1 and
            max(r["bank_age"][0] for r in use) <= min(r["bank_age"][1] for r in use)
        )
        result.append(paired)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a completed passing guest verdict")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        from check_pi_read_admission import passing_result
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or
                any(row["flags"] for row in packet["rows"]) or
                (mb and (mb["status"] or not passing_result(mb["result"])))):
            raise ValueError(f"SWE1 failed with flags {packet['flags']:#x}")
    packet["contrasts"] = timings(packet)
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
