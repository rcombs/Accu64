#!/usr/bin/env python3
"""Decode the warm VI and MI register read timing probe from RAW 1400."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">16I")
STATE = struct.Struct(">41I")
SAMPLE = struct.Struct(">6I")
MASK = (1 << 32) - 1
REPEATS = 32
MODES = ("format-off", "aperture-closed")
REGISTERS = {"VI_CURRENT": 0xa4400010, "VI_WIDTH": 0xa4400008, "MI_VERSION": 0xa4300004}
SCHEDULES = ("spaced", "adjacent")
ARMS = ("alu", "first-read", "second-read", "two-reads")
DEVICES = ("SP", "DPC", "DPC_START", "DPC_END", "DPC_CURRENT", "AI_STATUS", "AI_LEN", "PI", "SI")
SIZE = HEADER.size + len(MODES) * (
    STATE.size + REPEATS * len(REGISTERS) * len(SCHEDULES) * len(ARMS) * SAMPLE.size
)


def device_state(values):
    sp, dpc, _, _, _, ai, ai_len, pi, si = values
    if sp & 0xd != 1 or dpc & 0x740 or ai & 0x82000000 or ai_len or pi & 3 or si & 3:
        raise ValueError(f"Device was active: {dict(zip(DEVICES, values, strict=True))}")
    return dict(zip(DEVICES, values, strict=True))


def sample(words, source, expected, mask, seed):
    start, middle, end, first, second, consume = words
    if consume != (first + second) & MASK:
        raise ValueError(f"{source}: dependent ADDU result differs from its operands: {words}")
    for i, value in enumerate((first, second)):
        if mask & (1 << i):
            valid = value < 1024 if source == "VI_CURRENT" else value == expected
        else:
            valid = value == seed
        if not valid:
            raise ValueError(f"{source}: invalid producer result: {words}")
    issue, total = (middle - start) & MASK, (end - start) & MASK
    if not 0 < issue < total < 512:
        raise ValueError(f"{source}: invalid Count bracket: {words}")
    return dict(count=[start, middle, end], operands=[first, second], consume=consume,
                to_middle=issue, through_consumer=total, after_middle=total - issue)


def difference(left, right):
    return {key: left[key] - right[key] for key in ("to_middle", "through_consumer", "after_middle")}


def decode(packet):
    if len(packet) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, received {len(packet)}")
    header = HEADER.unpack_from(packet)
    seed = 0x45a9
    if header != (
        0x56495231, 1, 1, 0, 1, len(MODES), REPEATS, len(MODES), len(REGISTERS),
        len(SCHEDULES), len(ARMS), seed, *REGISTERS.values(), 0
    ):
        raise ValueError(f"Incomplete or incompatible probe: flags={header[3]:#x}, header={header}")
    offset = HEADER.size
    modes = {}
    for mode_index, mode in enumerate(MODES):
        snapshot = STATE.unpack_from(packet, offset)
        offset += STATE.size
        video, before, after = snapshot[:14], snapshot[14:23], snapshot[23:32]
        beam_initial, beam_ready, beam_wait = snapshot[32:35]
        first_refs, last_refs = snapshot[35:38], snapshot[38:41]
        expected_vi = (
            0x301e if mode_index else 0, 0x340000, 320, 1023, 0, 0x03e52239,
            525, 3093, 0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024,
        )
        if video[:4] + (0,) + video[5:] != expected_vi:
            raise ValueError(f"{mode}: wrong VI geometry: {video}")
        if mode_index:
            if (beam_initial ^ beam_ready) & 0x3fe == 0 or not 0 < beam_wait < 2000000:
                raise ValueError("The enabled beam did not advance")
        elif beam_initial != beam_ready or beam_wait:
            raise ValueError("Unexpected beam wait in the format-off control")
        states = [device_state(values) for values in (before, after)]
        for name, a, b in zip(DEVICES, before, after, strict=True):
            if (a ^ b) & (0xc2000000 if name == "AI_STATUS" else MASK):
                raise ValueError(f"{mode}: {name} changed during timed visits")
        if (first_refs[1] != 320 or last_refs[1] != 320 or not first_refs[2]
                or first_refs[2] != last_refs[2]):
            raise ValueError(f"{mode}: Width or MI version control changed")

        trials = {source: [] for source in REGISTERS}
        for _ in range(REPEATS):
            for i, source in enumerate(REGISTERS):
                trace = {}
                for schedule in SCHEDULES:
                    arms = {}
                    for mask, name in enumerate(ARMS):
                        arms[name] = sample(SAMPLE.unpack_from(packet, offset), source, first_refs[i], mask, seed)
                        offset += SAMPLE.size
                    trace[schedule] = dict(
                        absolute=arms,
                        minus_alu={arm: difference(arms[arm], arms["alu"]) for arm in ARMS[1:]},
                        pair_minus_first=difference(arms["two-reads"], arms["first-read"]),
                        pair_minus_second=difference(arms["two-reads"], arms["second-read"]),
                    )
                trace["adjacent_minus_spaced"] = {
                    arm: difference(trace["adjacent"]["absolute"][arm], trace["spaced"]["absolute"][arm])
                    for arm in ARMS
                }
                trials[source].append(trace)
        modes[mode] = dict(vi=video, device_states=states, beam=[beam_initial, beam_ready, beam_wait],
                           references=[dict(zip(REGISTERS, refs, strict=True)) for refs in (first_refs, last_refs)],
                           registers=trials)
    return dict(addresses=REGISTERS, modes=modes)


def ranges(rows):
    return {key: [min(row[key] for row in rows), max(row[key] for row in rows)]
            for key in ("to_middle", "through_consumer", "after_middle")}


def summary(result):
    modes = {}
    for mode, data in result["modes"].items():
        registers = {}
        for register, trials in data["registers"].items():
            schedules = {}
            for schedule in SCHEDULES:
                rows = [trial[schedule] for trial in trials]
                schedules[schedule] = dict(
                    absolute={arm: ranges([row["absolute"][arm] for row in rows]) for arm in ARMS},
                    minus_alu={arm: ranges([row["minus_alu"][arm] for row in rows]) for arm in ARMS[1:]},
                    pair_minus_first=ranges([row["pair_minus_first"] for row in rows]),
                    pair_minus_second=ranges([row["pair_minus_second"] for row in rows]),
                )
            schedules["adjacent_minus_spaced"] = {
                arm: ranges([trial["adjacent_minus_spaced"][arm] for trial in trials]) for arm in ARMS
            }
            registers[register] = schedules
        modes[mode] = dict(beam=data["beam"], references=data["references"], registers=registers)
    return modes


def check_timing(result):
    failures = []
    for mode, data in result["modes"].items():
        for register, trials in data["registers"].items():
            # These bands apply to the tested warm code and closed scanout
            # schedules. Score per-visit contrasts over the full sweep.
            one, two = ((5, 6), (11, 12)) if register == "MI_VERSION" else ((10, 12), (21, 22))
            for schedule in SCHEDULES:
                for arm, bounds in zip(ARMS[1:], (one, one, two), strict=True):
                    for edge in ("to_middle", "through_consumer"):
                        for n, t in enumerate(trials, 1):
                            observed = t[schedule]["minus_alu"][arm][edge]
                            if not bounds[0] <= observed <= bounds[1]:
                                failures.append(f"{mode} {register} {schedule} {arm} {edge} trial {n}: "
                                                f"{observed:+g} outside {bounds[0]:+d} to {bounds[1]:+d}")
    return failures


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--summary", action="store_true", help="Print signed and absolute ranges")
    cli.add_argument("--check-timing", action="store_true", help="Compare each read cost to the NTSC console bands")
    args = cli.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps(summary(result) if args.summary else result, indent=2))
    if args.check_timing:
        failures = check_timing(result)
        if failures:
            cli.exit(1, "\n".join(failures) + "\n")


if __name__ == "__main__":
    main()
