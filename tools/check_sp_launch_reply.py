#!/usr/bin/env python3
"""Decode RPL1 setup-write controls and the first SP FULL reply."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_full_cadence import BYTES, PHASES, REGION, counted, signed_difference
from check_sp_write_service import STATE, delta, elapsed
from scope_mailbox import decode as decode_mailbox

MODES = ("idle", "first-only", "plus-local", "plus-addresses", "both", "second-only")
WRITES = (0, 0x07, 0x0F, 0x1F, 0x3F, 0x3B)
LONG_IDLE = 0x20000
GAPS = (0, 4, 8, 16, 24, 32, 48, 64, 96, LONG_IDLE)
SHORT_GAPS = (0, 8, 16, 32, 64, 96, LONG_IDLE)
PLAN = tuple((width, gap, mode) for width, gaps in ((2048, GAPS), (16, SHORT_GAPS), (32, SHORT_GAPS))
             for gap in gaps for mode in range(len(MODES)))
COUNT = len(PLAN) * PHASES
HEADER = Struct(f">4s{11 + len(PLAN)}I")
ROW = Struct(">71I")
PROFILES = (0x1D, 0x1E)
PAIRS = ((1, 0), (2, 1), (3, 2), (4, 3), (4, 5), (5, 0))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2536, "RPL1"):
            raise ValueError("Expected a completed #2536 RPL1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RPL1 header")
    magic, version, profile, stride, count, flags, duration, code, primer, *tail = HEADER.unpack_from(data)
    if (magic != b"RPL1" or version != 1 or profile not in PROFILES or stride != ROW.size or count > COUNT
            or len(data) != HEADER.size + count * stride or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RPL1 layout or selector")
    video, origins = tail[:3], tail[3:]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, schedule, errors, digest, dest, command, size, dwell, delay, depth, phase, prime_value = w[:12]
        if cell != (COUNT - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected RPL1 cell {cell} at row {i}")
        group, requested = divmod(cell, PHASES)
        width, gap, mode = PLAN[group]
        bank, opening, prime, offer0, offer1, offer2, first, last_set, _, last, *_ = tuple(
            zip(w[12:38:2], w[13:38:2], strict=True))
        remaining, _, _, value, phase_stamp = w[38:43]
        before = dict(zip(STATE, w[43:51], strict=True))
        after = dict(zip(STATE, w[51:59], strict=True))
        mem, dram, bad_address, bad_value, polls, start_local, start_dram, live_full, live_busy, *arm = w[59:]
        writes = WRITES[mode]
        launched = int(bool(writes & 4)) | int(bool(writes & 32)) << 1
        full = int(launched == 3 and gap != LONG_IDLE)
        busy = int(launched != 0 and gap != LONG_IDLE)
        relative = delta(origins[group], phase_stamp)
        realized = 2 * (relative % 3) + delta(*opening) - 1
        valid_phase = (delta(*opening) in (1, 2) and delta(opening[0], phase_stamp) == 4
                       and relative < 0x80000000 and realized == phase and 0 < delta(*bank) <= 128
                       and 190 <= delta(bank[1], offer0[0]) <= 330)
        valid_plan = (arm == [width, gap, writes] and dest == REGION and command == (
            (2048 - width) << 20 | 127 << 12 | width - 1)
            and depth == launched.bit_count() and polls == schedule == 1
            and phase == requested and size == BYTES and dwell == delay == 0)
        valid_poll = (remaining == 0 and value == full and last_set == last == first and offer2 == (0, 0)
                      and (live_full, live_busy) == (full, busy)
                      and all(0 < delta(*span) <= 128 for span in (offer0, offer1, first))
                      and not after["full"] and not after["busy"])
        end_local = 0x1000 | ((128 * width) & 0xFFF) if launched else start_local
        end_dram = dest + launched.bit_length() * BYTES - (2048 - width) if launched else start_dram
        valid_payload = ((mem, dram) == (end_local, end_dram)
                         and prime_value == 0xF4A62B91 ^ (primer // 4)
                         and before["ri"] & after["ri"] & 0x20000
                         and before["dpc_current"] == after["dpc_current"]
                         and before["dpc_status"] == after["dpc_status"])
        steps = dict(first_length=delta(*offer0), between_lengths=delta(offer0[1], offer1[0]),
                     second_length=delta(*offer1), gap_to_full=delta(offer1[1], first[0]),
                     full_read=delta(*first), total=delta(offer0[0], first[1]))
        rows.append(dict(cell=cell, mode=MODES[mode], width=width, gap=gap, writes=writes,
                         launched=launched, phase=phase, realized=realized, flags=errors, digest=digest,
                         bank=bank, bank_age=elapsed(bank, offer0), phase_stamp=phase_stamp,
                         opening=opening, primer=prime, primer_word=prime_value, offers=(offer0, offer1),
                         first=first, last=last, live=(live_full, live_busy), value=value, remaining=remaining,
                         start=(start_local, start_dram), end=(mem, dram), before=before, after=after,
                         bad_address=bad_address, bad_value=bad_value, steps=steps,
                         valid=bool(valid_phase and valid_plan and valid_poll and valid_payload)))
    return dict(profile=profile, count=count, flags=flags, duration=duration, video=video, code=code,
                primer=primer, origins=origins, mailbox=mailbox, rows=rows)


def contrasts(packet):
    by_case = {(r["width"], r["gap"], r["mode"], r["phase"]): r for r in packet["rows"]
               if r["valid"] and not r["flags"] & ~32}
    comparisons = []
    for width, gaps in ((2048, GAPS), (16, SHORT_GAPS), (32, SHORT_GAPS)):
        for gap in gaps:
            for phase in range(PHASES):
                for high, low in PAIRS:
                    a = by_case.get((width, gap, MODES[high], phase))
                    b = by_case.get((width, gap, MODES[low], phase))
                    if not a or not b or max(a["bank_age"][0], b["bank_age"][0]) > min(
                            a["bank_age"][1], b["bank_age"][1]):
                        continue
                    bands = {k: signed_difference(counted(0, a["steps"][k]), counted(0, b["steps"][k]))
                             for k in a["steps"]}
                    comparisons.append(dict(width=width, gap=gap, phase=phase,
                                            high=a["mode"], low=b["mode"], bands=bands))
    return comparisons


def check(packet):
    if (packet["count"] != COUNT or packet["flags"] or (packet["code"], packet["primer"]) != (0x801A6000, REGION)
            or packet["video"] != [0, 0, 0x03FF0000]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"RPL1 profile {packet['profile']:#x} failed with flags {packet['flags']:#x}")
    bad = [(r["cell"], r["flags"]) for r in packet["rows"] if not r["valid"] or r["flags"]]
    if bad:
        raise ValueError(f"Invalid RPL1 visits: {bad[:8]}")
    for row in packet["rows"]:
        s = row["steps"]
        gaps = (s["first_length"], s["between_lengths"], s["second_length"], s["gap_to_full"])
        if gaps != (1, 6, 1, 4 + row["gap"] // 2):
            raise ValueError(f"Incorrect offer or opening interval at cell {row['cell']}")
    if len(contrasts(packet)) != COUNT:
        raise ValueError("Missing same-phase RPL1 setup comparison")


def outcomes(packet):
    return {r["cell"]: (r["digest"], r["end"] if r["launched"] else None, r["value"], r["live"])
            for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(path.read_bytes()) for path in args.packets]
        print(json.dumps(dict(packets=packets, contrasts=[contrasts(p) for p in packets]), indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("RPL1 reciprocal witnesses differ")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
