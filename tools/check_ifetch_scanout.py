#!/usr/bin/env python3
"""Decode the standalone I-cache demand phase sweep."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">16I")
DEVICES = struct.Struct(">10I")
VI = struct.Struct(">14I")
ARM = struct.Struct(">9I")
MODES = ("format-off", "aperture-closed", "visible-aa0")
DEVICE_NAMES = ("SP", "DPC", "DPC_START", "DPC_END", "DPC_CURRENT",
                "AI_STATUS", "AI_LEN", "PI", "SI", "VI_CONTROL")
BEAMS, SLOTS, PHASES = (100, 320), (0, 7), 64
FIRST_PHASE, PHASE_STEP = 64, 42
MASK = (1 << 32) - 1
SIZE = HEADER.size + len(MODES) * (2 * DEVICES.size + VI.size +
                                  len(BEAMS) * len(SLOTS) * PHASES * 2 * ARM.size)


def state(words, control):
    sp, dpc, _, _, _, ai, ai_len, pi, si, vi = words
    if (sp & 0xd != 1 or dpc & 0x740 or ai & 0x82000000 or ai_len
            or pi & 3 or si & 3 or vi != control):
        raise ValueError(f"Device was active: {dict(zip(DEVICE_NAMES, words, strict=True))}")
    return dict(zip(DEVICE_NAMES, words, strict=True))


def sample(words, beam, slot, delay):
    begin, end, tag, line, requested, edge_lo, edge_hi, beam_edge, beam_after = words
    if (tag, line, requested) != (0x6100 | slot, beam, delay):
        raise ValueError(f"Unexpected sample layout or return signature: {words}")
    if beam and (beam_edge & 0x3fe != beam or beam_after != beam_edge):
        raise ValueError(f"Sample crossed the selected line: {words}")
    count = (end - begin) & MASK
    aperture = (edge_hi - edge_lo) & MASK
    after_edge = (begin - edge_hi) & MASK
    if not (0 < count < 512 and aperture < 1024 and delay <= after_edge < delay + 128):
        raise ValueError(f"Invalid Count or delay bracket: {words}")
    if not beam and any((aperture, beam_edge, beam_after)):
        raise ValueError(f"Format-off control unexpectedly used the beam: {words}")
    return dict(begin=begin, end=end, count=count, tag=f"{tag:04x}",
                edge_count=[edge_lo, edge_hi], phase_count=[after_edge, after_edge + aperture],
                beam_edge=beam_edge, beam_after=beam_after)


def decode(packet):
    if len(packet) != SIZE:
        raise ValueError(f"Expected {SIZE} packet bytes, received {len(packet)}")
    magic, version, ready, failed, target, caller, origin, tv, phases, first, step, *layout = HEADER.unpack_from(packet)
    if (target, origin) not in ((0x80380020, 0x340000), (0x80240020, 0x200000)):
        raise ValueError("Unexpected scanout or target address")
    if (magic, version, ready, failed, tv, phases, first, step, *layout) != (
            0x49465332, 1, 1, 0, 1, PHASES, FIRST_PHASE, PHASE_STEP, *BEAMS, *SLOTS, len(MODES)):
        raise ValueError(f"Incomplete or incompatible fixture: flags={failed:#x}, header={HEADER.unpack_from(packet)}")
    if caller & 31 or any((caller + body - target - neighbor) % 16384 == 0
                          for body in (0, 32) for neighbor in (-32, 0, 32)):
        raise ValueError("Count body conflicts with a target cache index")

    results = {}
    offset = HEADER.size
    for index, mode in enumerate(MODES):
        before = DEVICES.unpack_from(packet, offset)
        after = DEVICES.unpack_from(packet, offset + DEVICES.size)
        video = VI.unpack_from(packet, offset + 2 * DEVICES.size)
        offset += 2 * DEVICES.size + VI.size
        control = 0x301e if index else 0
        hstart = 0x006c02ec if mode == "visible-aa0" else 0
        expected_video = (
            control, origin, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
            hstart, 0x002501ff, 0x000e0204, 512, 1024,
        )
        if video[:4] + (0,) + video[5:] != expected_video:
            raise ValueError(f"Unmatched NTSC geometry in {mode}: {video}")
        states = [state(words, control) for words in (before, after)]
        for i, (a, b) in enumerate(zip(before, after, strict=True)):
            if (a ^ b) & (0xc2000000 if DEVICE_NAMES[i] == "AI_STATUS" else MASK):
                raise ValueError(f"{mode}: {DEVICE_NAMES[i]} changed during the sweep")

        pairs = []
        for beam in BEAMS:
            for slot in SLOTS:
                for phase in range(PHASES):
                    delay = FIRST_PHASE + PHASE_STEP * phase
                    arms = []
                    for _ in range(2):
                        arms.append(sample(ARM.unpack_from(packet, offset), beam if index else 0, slot, delay))
                        offset += ARM.size
                    warm, cold = arms
                    pairs.append(dict(line=beam if index else None, slot=slot, delay=delay,
                                      warm=warm, cold=cold, cold_minus_warm=cold["count"] - warm["count"]))
        results[mode] = dict(vi=video, device_states=states, pairs=pairs)

    quiet = results["aperture-closed"]["pairs"]
    for visible, closed in zip(results["visible-aa0"]["pairs"], quiet, strict=True):
        visible["cold_minus_closed"] = visible["cold"]["count"] - closed["cold"]["count"]
        visible["penalty_minus_closed"] = visible["cold_minus_warm"] - closed["cold_minus_warm"]
    return dict(target=f"{target:08x}", caller=f"{caller:08x}", origin=f"{origin:06x}", modes=results)


def summary(result):
    stats = {
        mode: dict(warm=Counter(pair["warm"]["count"] for pair in entry["pairs"]),
                   cold=Counter(pair["cold"]["count"] for pair in entry["pairs"]),
                   cold_minus_warm=Counter(pair["cold_minus_warm"] for pair in entry["pairs"]))
        for mode, entry in result["modes"].items()
    }
    visible = result["modes"]["visible-aa0"]["pairs"]
    for name in ("cold_minus_closed", "penalty_minus_closed"):
        stats["visible-aa0"][name] = Counter(pair[name] for pair in visible)
    return stats


def visible_peaks(result):
    pairs = result["modes"]["visible-aa0"]["pairs"]
    return {(beam, slot): max(min(pair["cold_minus_closed"], pair["penalty_minus_closed"]) for pair in pairs
                              if (pair["line"], pair["slot"]) == (beam, slot))
            for beam in BEAMS for slot in SLOTS}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--summary", action="store_true", help="Print histograms instead of every sample")
    cli.add_argument("--check-tail", action="store_true", help="Require a visible tail in each line and slot sweep")
    args = cli.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps(summary(result) if args.summary else result, indent=2, sort_keys=True))
    if args.check_tail:
        # A coarse contrast for this schedule. Each qualified peak is well
        # separated from the one-Count changes due to Count rounding.
        missing = [(beam, slot, peak) for (beam, slot), peak in visible_peaks(result).items() if peak < 8]
        if missing:
            cli.exit(1, f"Expected both visible contrasts to reach +8 Count per line and slot, got {missing}\n")


if __name__ == "__main__":
    main()
