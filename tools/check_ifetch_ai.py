#!/usr/bin/env python3
"""Decode the closed-aperture instruction-demand probe with silent AI DMA."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">20I")
PHASES = (-384, -160, -104, -80, -64, -56, -48, -40, -32, -24, -16, -8,
          0, 8, 16, 24, 32, 40, 48, 56, 64, 96, 160, 384)
OFFSETS = struct.Struct(f">{len(PHASES)}i")
STATE = struct.Struct(">38I")
ARM = struct.Struct(">17I")
VISITS = 4
MODES = ("enabled-empty", "active-silence")
DEVICES = ("SP", "DPC", "DPC_START", "DPC_END", "DPC_CURRENT", "PI", "SI",
           "AI_STATUS", "AI_LEN", "VI_CONTROL", "HSTART", "MI")
SLOT, BEAT, PCM_BYTES, READ_LEAD = 4, 2931, 4096, 16
SIZE = HEADER.size + OFFSETS.size + VISITS * len(MODES) * (STATE.size + len(PHASES) * 2 * ARM.size)
MASK = (1 << 32) - 1


def signed(value):
    return ((value + (1 << 31)) & MASK) - (1 << 31)


def check_device_state(words, active):
    sp, dpc, _, _, _, pi, si, status, length, vi, hstart, _ = words
    busy = 0x40000000 if active else 0
    if (sp & 0xd != 1 or dpc & 0x740 or pi & 3 or si & 3 or vi != 0x13016 or hstart
            or status & 0xc0000000 != busy or bool(length) != active):
        raise ValueError(f"Unexpected device or AI queue state: {dict(zip(DEVICES, words, strict=True))}")
    return dict(zip(DEVICES, words, strict=True))


def sample(words, requested, active):
    (begin, end, tag, deadline, before_lo, before_hi, before_len, after_lo, after_hi, after_len,
     edge_lo, edge_hi, edge_len, ai_before, ai_after, beam_before, beam_after) = words
    duration = signed(end - begin)
    order = [signed(t - before_lo) for t in (before_lo, before_hi, begin, end, after_lo, after_hi)]
    aperture = signed(edge_hi - edge_lo)
    expected_deadline = (edge_lo + aperture // 2 + BEAT + requested - READ_LEAD) & MASK
    if (tag != 0x6100 | SLOT or not 0 < duration < 512 or order != sorted(order) or order[-1] >= 1024
            or not 0 <= signed(before_lo - deadline) < 512 or deadline != expected_deadline
            or not 0 <= aperture < 512):
        raise ValueError(f"Invalid Count or return witness at phase {requested}: {words}")
    busy = 0x40000000 if active else 0
    if (ai_before & 0xc0000000 != busy or ai_after & 0xc0000000 != busy
            or max(beam_before, beam_after) >= 1024):
        raise ValueError(f"Unexpected AI status or beam: {words}")
    if active:
        if (not 0 < after_len <= before_len <= edge_len <= PCM_BYTES
                or before_len - after_len not in (0, 8) or (edge_len | before_len | after_len) & 7):
            raise ValueError(f"Invalid live silent descriptor: {words}")
    elif any((edge_len, before_len, after_len, aperture)):
        raise ValueError(f"The enabled-empty control contained a descriptor: {words}")

    observed = [before_lo, after_hi] if before_len - after_len == 8 else None
    return dict(
        count=duration, demand=[begin, end], tag=f"{tag:04x}", deadline=deadline,
        prior_edge=[edge_lo, edge_hi] if active else None, prior_length=edge_len,
        length_reads=[[before_lo, before_hi, before_len], [after_lo, after_hi, after_len]],
        prior_prediction_from_start=[signed(edge_lo + BEAT - 1 - begin),
                                     signed(edge_hi + BEAT + 1 - begin)] if active else None,
        observed_decrement_from_start=[signed(t - begin) for t in observed] if observed else None,
        observed_decrement_from_end=[signed(t - end) for t in observed] if observed else None,
        status=[ai_before, ai_after], beam=[beam_before, beam_after],
    )


def decode(packet):
    if len(packet) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, received {len(packet)}")
    (magic, version, ready, failed, tv, completed, target, caller, pcm, length, dac, beat,
     visits, phases, first_guard, last_guard, drained, entry_ai, pcm_or, _) = HEADER.unpack_from(packet)
    placements = {0x80380020: (0x340000, 0x480000), 0x80240020: (0x200000, 0x480000),
                  0x80580020: (0x540000, 0x680000)}
    if target not in placements or pcm != placements[target][1]:
        raise ValueError("Unexpected instruction-fetch target")
    origin = placements[target][0]
    if (magic, version, ready, failed, tv, completed, length, dac, beat, visits, phases,
        first_guard, last_guard, drained, pcm_or) != (
            0x49464132, 1, 1, 0, 1, 2 * VISITS, PCM_BYTES, 0x5f0, BEAT, VISITS, len(PHASES),
            0x4e1a1309, 0xa09752e3, (1 << VISITS) - 1, 0
    ) or OFFSETS.unpack_from(packet, HEADER.size) != PHASES:
        raise ValueError(f"Incomplete or incompatible fixture: flags={failed:#x}, completed={completed}, drained={drained:#x}")
    if caller & 31 or any((caller + body - target - neighbor) % 16384 == 0
                          for body in (0, 32) for neighbor in (-32, 0, 32)):
        raise ValueError("Caller conflicts with a target instruction-cache index")

    results = []
    offset = HEADER.size + OFFSETS.size
    for visit in range(VISITS):
        modes = {}
        for mode_index, mode in enumerate(MODES):
            state = STATE.unpack_from(packet, offset)
            offset += STATE.size
            before, after, video = state[:12], state[12:24], state[24:]
            expected_vi = (0x13016, origin, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
                           0, 0x002501ff, 0x000e0204, 512, 1024)
            if video[:4] + (0,) + video[5:] != expected_vi or before[:7] != after[:7]:
                raise ValueError(f"VI geometry or another observed device changed in visit {visit}, {mode}")
            states = [check_device_state(words, bool(mode_index)) for words in (before, after)]
            pairs = []
            for phase in PHASES:
                arms = []
                for _ in range(2):
                    arms.append(sample(ARM.unpack_from(packet, offset), phase, bool(mode_index)))
                    offset += ARM.size
                warm, cold = arms
                pairs.append(dict(requested_phase=phase, warm=warm, cold=cold,
                                  cold_minus_warm=cold["count"] - warm["count"]))
            times = []
            for i in range(len(PHASES)):
                phase = (i + visit * 7) % len(PHASES)
                if visit & 1:
                    phase = len(PHASES) - 1 - phase
                order = ("cold", "warm") if (phase + visit) & 1 else ("warm", "cold")
                times.extend(pairs[phase][arm]["length_reads"][0][0] for arm in order)
            if any(signed(b - a) <= 0 for a, b in zip(times, times[1:])):
                raise ValueError(f"Visit {visit} did not execute the requested phase and arm order")
            modes[mode] = dict(vi=video, device_states=states, pairs=pairs)
        for active, empty in zip(modes[MODES[1]]["pairs"], modes[MODES[0]]["pairs"], strict=True):
            active["cold_minus_empty_cold"] = active["cold"]["count"] - empty["cold"]["count"]
            active["penalty_minus_empty_penalty"] = active["cold_minus_warm"] - empty["cold_minus_warm"]
        results.append(modes)
    return dict(target=f"{target:08x}", caller=f"{caller:08x}", pcm=f"{pcm:06x}", slot=SLOT,
                loader_ai_status=entry_ai, visits=results)


def summary(result):
    summary = {}
    for mode in MODES:
        pairs = [pair for visit in result["visits"] for pair in visit[mode]["pairs"]]
        entry = dict(
            warm=Counter(pair["warm"]["count"] for pair in pairs),
            cold=Counter(pair["cold"]["count"] for pair in pairs),
            cold_minus_warm=Counter(pair["cold_minus_warm"] for pair in pairs),
        )
        if mode == MODES[1]:
            for key in ("cold_minus_empty_cold", "penalty_minus_empty_penalty"):
                entry[key] = Counter(pair[key] for pair in pairs)
            for arm in ("warm", "cold"):
                edge = [pair[arm] for pair in pairs if pair[arm]["observed_decrement_from_start"] is not None]
                entry[f"{arm}_with_observed_decrement"] = Counter(sample["count"] for sample in edge)
            entry["matched_edge_tail_pairs"] = len(edge_tails(result))
        summary[mode] = entry
    return summary


def edge_tails(result):
    return [pair for visit in result["visits"] for pair in visit[MODES[1]]["pairs"]
            if pair["cold"]["observed_decrement_from_start"] is not None
            and min(pair["cold_minus_empty_cold"], pair["penalty_minus_empty_penalty"]) >= 8]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--summary", action="store_true", help="Print signed and absolute histograms")
    cli.add_argument("--check-edge-tail", action="store_true", help="Require a matched cold tail with an observed LEN decrement")
    args = cli.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps(summary(result) if args.summary else result, indent=2, sort_keys=True))
    if args.check_edge_tail and not edge_tails(result):
        cli.exit(1, "Expected both matched cold contrasts to reach +8 Count on a recorded AI_LEN decrement\n")


if __name__ == "__main__":
    main()
