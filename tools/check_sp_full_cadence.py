#!/usr/bin/env python3
"""Decode #2536 RPF1 bounded outbound SP register polls."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_write_service import STATE, delta, elapsed
from scope_mailbox import decode as decode_mailbox

OFFSETS = (0, 8, 136, 1032)
PHASES = 6
MODES = ("natural-full", "fixed-full", "fixed-busy", "fixed-nop")
PLAN = tuple(
    (offset, mode, depth, polls)
    for offset in OFFSETS
    for mode, depth, polls in (
        *((0, 2, n) for n in (1, 2, 4, 16, 256)),
        *((1, depth, n) for n in (1, 256) for depth in range(3)),
    )
) + tuple((offset, mode, depth, 256)
          for offset in (OFFSETS[0], OFFSETS[-1]) for mode in (2, 3) for depth in range(3))
PROFILES = (0x1B, 0x1C)
COUNT = len(PLAN) * PHASES
HEADER = Struct(f">4s{11 + len(PLAN)}I")
ROW = Struct(">68I")
REGION = 0x400000
BYTES = 128 * 2048


def signed_difference(later, earlier):
    return later[0] - earlier[1], later[1] - earlier[0]


def counted(first, last):
    """Bound the difference between two Count samples with unknown halves."""
    clocks = delta(first, last)
    return clocks - 1, clocks + 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2536, "RPF1"):
            raise ValueError("Expected a completed #2536 RPF1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RPF1 header")
    magic, version, profile, stride, count, flags, duration, code, primer, *tail = HEADER.unpack_from(data)
    if (magic != b"RPF1" or version != 1 or profile not in PROFILES or stride != ROW.size or count > COUNT
            or len(data) != HEADER.size + count * stride or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RPF1 layout or selector")
    video, origins = tail[:3], tail[3:]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, mode, errors, digest, dest, command, size, dwell, delay, depth, phase, prime_value = w[:12]
        if cell != (COUNT - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected RPF1 cell {cell} at row {i}")
        group, requested = divmod(cell, PHASES)
        offset, expected_mode, expected_depth, expected_polls = PLAN[group]
        bank, opening, prime, offer0, offer1, offer2, first, last_set, _, last, *_ = tuple(
            zip(w[12:38:2], w[13:38:2], strict=True))
        remaining, _, _, poll_value, phase_stamp = w[38:43]
        before = dict(zip(STATE, w[43:51], strict=True))
        after = dict(zip(STATE, w[51:59], strict=True))
        mem, dram, bad_address, bad_value, polls, start_local, start_dram, live_full, live_busy = w[59:]
        relative = delta(origins[group], phase_stamp)
        realized = 2 * (relative % 3) + delta(*opening) - 1
        valid_phase = (delta(*opening) in (1, 2) and delta(opening[0], phase_stamp) == 4
                       and relative < 0x80000000 and realized == phase and 0 < delta(*bank) <= 128
                       and 190 <= delta(bank[1], offer0[0]) <= 330)
        valid_plan = (dest == REGION + offset and mode == expected_mode and depth == expected_depth
                      and polls == expected_polls and phase == requested and command == ((127 << 12) | 2047)
                      and size == BYTES and dwell == delay == 0)
        expected_full, expected_busy = int(depth == 2), int(depth != 0)
        expected_value = expected_busy if mode == 2 else 0 if mode == 3 else expected_full
        valid_poll = (remaining == 0 and poll_value == expected_value and last_set == last and offer2 == (0, 0)
                      and (live_full, live_busy) == (expected_full, expected_busy)
                      and all(0 < delta(*x) <= 128 for x in (offer0, offer1, first, last))
                      and delta(offer0[0], last[1]) <= 7000
                      and not after["full"] and not after["busy"])
        valid_payload = (mem == (0x1000 if depth else start_local & 0x1FF8)
                         and dram == (dest + depth * BYTES if depth else start_dram)
                         and prime_value == 0xF4A62B91 ^ (primer // 4)
                         and before["ri"] & after["ri"] & 0x20000
                         and before["dpc_current"] == after["dpc_current"]
                         and before["dpc_status"] == after["dpc_status"])
        rows.append(dict(cell=cell, offset=offset, mode=MODES[expected_mode], depth=depth, polls=polls, phase=phase,
                         realized=realized, flags=errors, digest=digest, bank=bank, phase_stamp=phase_stamp,
                         opening=opening, primer=prime, primer_word=prime_value, offers=(offer0, offer1),
                         first=first, last=last, poll_value=poll_value, remaining=remaining,
                         live=(live_full, live_busy), start=(start_local, start_dram), end=(mem, dram),
                         before=before, after=after, bad_address=bad_address, bad_value=bad_value,
                         valid=bool(valid_phase and valid_plan and valid_poll and valid_payload),
                         setup=elapsed(offer0, offer1), to_first=elapsed(offer1, first),
                         first_width=delta(*first), last_width=delta(*last),
                         openings=counted(first[0], last[0]), closings=counted(first[1], last[1])))

    by_visit = {(r["offset"], r["mode"], r["depth"], r["polls"], r["phase"]): r for r in rows}
    for r in rows:
        peer = by_visit.get((0, r["mode"], r["depth"], r["polls"], r["phase"]))
        if peer:
            r["offset_contrast"] = signed_difference(r["openings"], peer["openings"])
        peer = by_visit.get((r["offset"], r["mode"], 0, r["polls"], r["phase"]))
        if peer:
            r["depth_contrast"] = signed_difference(r["openings"], peer["openings"])
    return dict(profile=profile, count=count, flags=flags, duration=duration, video=video, code=code, primer=primer,
                origins=origins, mailbox=mailbox, rows=rows)


def passed(packet):
    return (packet["count"] == COUNT and not packet["flags"]
            and (packet["code"], packet["primer"]) == (0x801A6000, REGION)
            and packet["video"] == [0, 0, 0x03FF0000]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(r["valid"] and not r["flags"] for r in packet["rows"]))


def contents(packet):
    return {r["cell"]: (r["digest"], r["primer_word"], r["poll_value"], r["live"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        for packet in packets:
            if args.check and not passed(packet):
                errors = [(r["cell"], r["flags"], r["valid"]) for r in packet["rows"] if r["flags"] or not r["valid"]]
                raise ValueError(f"RPF1 profile {packet['profile']:#x} count {packet['count']} flags "
                                 f"{packet['flags']:#x}, failing cells {errors[:8]}")
        if args.reciprocal and (
                len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                or any(p["count"] != COUNT for p in packets) or contents(packets[0]) != contents(packets[1])):
            raise ValueError("RPF1 reciprocal outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
