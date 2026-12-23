#!/usr/bin/env python3
"""Decode fixed-layout I-cache redirect samples and signed timing contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">40I")
SAMPLES = {1: struct.Struct(">5I"), 2: struct.Struct(">8I"), 3: struct.Struct(">16I")}
MODES = ("collision", "rewarm", "relocated")
VISITS = 8
MASK = 0xffffffff
DEVICES = ("vi_control", "beam", "h_start", "v_start", "ai_control", "ai_len",
           "ai_status", "sp_status", "sp_full", "sp_busy", "dpc_status", "mi",
           "pi", "si", "ri_refresh")


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Incomplete collision report header ({len(raw)} bytes)")
    magic, version, ready, failed, completed, tv, body, helper, relocated, runner, *state = HEADER.unpack_from(raw)
    layout = SAMPLES.get(version)
    if (magic, ready) != (0x49435231, 1) or layout is None or completed not in (0, VISITS * len(MODES)):
        raise ValueError("Missing or invalid collision report header")
    size = HEADER.size + VISITS * len(MODES) * layout.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    visits = []
    samples = layout.iter_unpack(raw[HEADER.size:])
    for visit in range(completed // len(MODES)):
        arms = {}
        for mode in MODES:
            start, returned, synced, value, helper_lines, *refresh = next(samples)
            arms[mode] = dict(count=[start, returned, synced], elapsed=(returned - start) & MASK,
                              sync_tail=(synced - returned) & MASK, value=value, helper_lines=helper_lines)
            if refresh:
                lower, upper, register = refresh[:3]
                arms[mode].update(refresh=register, refresh_edge=[lower, upper],
                                  refresh_age=[(start - upper) & MASK, (start - lower) & MASK])
            if version == 3:
                before0, before1, after1, after2, checkpoint, checkpoint_next, origin, phase = refresh[3:]
                opening_half = ((before1 - before0) & MASK) - 1
                closing_half = ((after1 - returned) & MASK) - 1
                checkpoint_half = ((checkpoint_next - checkpoint) & MASK) - 1
                cycles = 2 * ((returned - start) & MASK) + closing_half - opening_half
                prefix = 2 * ((checkpoint - start) & MASK) + checkpoint_half - opening_half
                arms[mode].update(phase=phase, measured_phase=2 * (((start - origin) & MASK) % 3) + opening_half,
                                  stamps=[before0, before1, start, returned, after1, after2],
                                  checkpoint_stamps=[checkpoint, checkpoint_next], origin=origin,
                                  cycles=cycles, prefix_cycles=prefix, suffix_cycles=cycles - prefix)
        visit_report = dict(visit=visit, order=list(MODES[::(-1 if visit & 1 else 1)]), arms=arms,
                            collision_minus_rewarm=arms["collision"]["elapsed"] - arms["rewarm"]["elapsed"],
                            collision_minus_relocated=arms["collision"]["elapsed"] - arms["relocated"]["elapsed"])
        if version == 3:
            for control in ("rewarm", "relocated"):
                visit_report[f"collision_minus_{control}_cycles"] = arms["collision"]["cycles"] - arms[control]["cycles"]
        visits.append(visit_report)
    return dict(sha256=sha256(raw).hexdigest(), version=version, failed=failed, completed=completed, tv=tv,
                addresses=dict(body=body, helper=helper, relocated=relocated, runner=runner,
                               jr=helper + 0x178, sequential=helper + 0x180),
                before=dict(zip(DEVICES, state[:15], strict=True)),
                after=dict(zip(DEVICES, state[15:], strict=True)), visits=visits)


def bands(packets):
    rows = [row for packet in packets for row in packet["visits"]]
    if not rows:
        return {}
    values = {name: [row["arms"][name]["elapsed"] for row in rows] for name in MODES}
    for name in ("collision_minus_rewarm", "collision_minus_relocated"):
        values[name] = [row[name] for row in rows]
    return {name: (min(samples), max(samples)) for name, samples in values.items()}


def cycle_bands(packet):
    if packet["version"] < 3:
        return {}
    samples = {}
    for row in packet["visits"]:
        for mode, arm in row["arms"].items():
            samples.setdefault((arm["phase"] % 3, mode), []).append(arm)
    phases = {}
    for (phase, mode), arms in sorted(samples.items()):
        fields = {}
        for key in ("cycles", "prefix_cycles", "suffix_cycles"):
            values = [arm[key] for arm in arms]
            fields[key] = (min(values), max(values))
        phases.setdefault(phase, {})[mode] = fields
    return phases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        references = [decode(path.read_bytes()) for path in args.reference]
        report["bands"] = bands([report])
        if report["version"] == 3:
            report["cycle_bands_by_residue"] = cycle_bands(report)
        if references:
            report["references"] = [ref["sha256"] for ref in references]
            report["reference_bands"] = bands(references)
            report["signed_deviation"] = {
                name: (lo - report["reference_bands"][name][1], hi - report["reference_bands"][name][0])
                for name, (lo, hi) in report["bands"].items()
                if name in report["reference_bands"]
            }
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    return int(bool(report["failed"]))


if __name__ == "__main__":
    raise SystemExit(main())
