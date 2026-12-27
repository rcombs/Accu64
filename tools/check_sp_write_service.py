#!/usr/bin/env python3
"""Decode #2536 RSW1 outgoing SP DMA rate, queue, and observer captures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s13I")
ROWS = {2: Struct(">62I"), 3: Struct(">63I")}
PHASES = 6
PLACEMENTS = (0x400008, 0x400408, 0x3E7008, 0x3E7408)
LONG_SHAPES = ((4096, 256), (4096, 64), (2048, 128), (1024, 256))
SHORT_SHAPES = ((512, 1), (1024, 1), (512, 2))
SHAPES = LONG_SHAPES + SHORT_SHAPES
SCHEDULES = ("queue-tight", "queue-spaced", "single-tight", "single-spaced", "single-quiet")
PLAN = [(shape, schedule) for shape in range(len(LONG_SHAPES)) for schedule in range(len(SCHEDULES))]
PLAN.extend((shape, 2) for shape in range(len(LONG_SHAPES), len(SHAPES)))
COUNT = len(PLACEMENTS) * len(PLAN) * PHASES
PROFILES = (0x13, 0x14)
MASK = (1 << 32) - 1
BUDGET = 0x20000
STATE = ("ri", "dpc_current", "dpc_status", "mi", "vi_control", "sp_status", "full", "busy")


def delta(a, b):
    return (b - a) & MASK


def span_event(last, clear):
    return (last[0], clear[1]) if last != (0, 0) and clear != (0, 0) else None


def elapsed(start, end):
    return (delta(start[1], end[0]), delta(start[0], end[1])) if start and end else None


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2536, "RSW1"):
            raise ValueError("Expected a completed #2536 RSW1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RSW1 header")
    magic, version, profile, stride, count, flags, duration, *state = HEADER.unpack_from(data)
    origins, video = state[:len(PLACEMENTS)], state[len(PLACEMENTS):]
    layout = ROWS.get(version)
    if (magic != b"RSW1" or not layout or profile not in PROFILES or stride != layout.size or count > COUNT
            or len(data) != HEADER.size + count * layout.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RSW1 layout or selector")

    rows = []
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        cell, schedule, errors, digest, dest, command, size, dwell, delay, offers, phase, primer_word = w[:12]
        which, requested = divmod(cell, PHASES)
        placement, arm = divmod(which, len(PLAN))
        shape, observer = PLAN[arm]
        if placement >= len(PLACEMENTS) or schedule >= len(SCHEDULES):
            raise ValueError("Incorrect RSW1 cell")
        width, height = SHAPES[shape]
        queued = schedule < 2
        bank, opening, primer, *samples = tuple(zip(w[12:38:2], w[13:38:2], strict=True))
        offer0, offer1, offer2, first_poll, last_full0, last_full1, free_full0, free_full1, last_busy, free_busy = samples
        first_retire = span_event(last_full0, free_full0)
        second_retire = span_event(last_full1, free_full1)
        idle = span_event(last_busy, free_busy)
        final_offer = offer2 if queued else offer0
        half = delta(*opening)
        phase_stamp = w[42] if version == 3 else (opening[0] + 4) & MASK
        state = 43 if version == 3 else 42
        relative = delta(origins[placement], phase_stamp)
        realized = 2 * (relative % 3) + half - 1
        timing = dict(first_service=elapsed(offer0, first_retire if queued else idle),
                      middle_service=elapsed(first_retire, second_retire),
                      final_service=elapsed(second_retire, idle),
                      drain=elapsed(final_offer, idle),
                      third_offer=elapsed(offer1, offer2) if queued else None)
        plan_ok = (cell == (COUNT - 1 - i if profile == PROFILES[1] else i) and requested == phase
                   and observer == schedule and dest == PLACEMENTS[placement]
                   and command == ((height - 1) << 12 | (width - 1)) and size == width * height
                   and offers == (3 if queued else 1) and dwell == (48 if schedule in (1, 3) else 0)
                   and ((delay > 0) == (schedule == 4)))
        phase_ok = (half in (1, 2) and delta(opening[0], phase_stamp) == 4 and phase == realized and relative < 0x80000000
                    and delta(*bank) <= 128 and 190 <= delta(bank[1], offer0[0]) <= 330)
        rows.append(dict(cell=cell, schedule=SCHEDULES[schedule], flags=errors, hash=digest, dest=dest,
                         page_offset=dest & 0x7FF, shape=shape, width=width, height=height, bytes=size,
                         command=command, dwell=dwell, delay=delay, descriptors=offers,
                         phase=phase, realized=realized, plan_ok=plan_ok, phase_ok=phase_ok,
                         bank=bank, bank_age=delta(bank[1], offer0[0]), opening=opening, phase_stamp=phase_stamp,
                         primer=primer, primer_word=primer_word, primer_address=dest - 8,
                         offers=(offer0, offer1, offer2)[:offers], first_poll=first_poll,
                         full_last=(last_full0, last_full1), full_free=(free_full0, free_full1),
                         busy_last=last_busy, busy_free=free_busy, timing=timing,
                         polls=tuple(BUDGET - n if n else 0 for n in w[38:41]), done=w[41],
                         before=dict(zip(STATE, w[state:state + 8], strict=True)),
                         after=dict(zip(STATE, w[state + 8:state + 16], strict=True)),
                         mem_addr=w[-4], dram_addr=w[-3], bad_address=w[-2], bad_value=w[-1]))
    return dict(version=version, profile=profile, count=count, expected=COUNT, flags=flags, origins=origins, duration=duration,
                vi=video, mailbox=mailbox, rows=rows)


def passed(packet):
    return (packet["count"] == COUNT and packet["flags"] == 0 and packet["vi"] == [0, 0, 0x03FF0000]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(r["plan_ok"] and r["phase_ok"] and r["done"] and not r["flags"] for r in packet["rows"]))


def summary(packets):
    groups = defaultdict(list)
    for packet in packets:
        for row in packet["rows"]:
            groups[row["dest"], row["shape"], row["schedule"]].append(row)
    result = []
    for (dest, shape, schedule), rows in sorted(groups.items()):
        envelope = {}
        for field in rows[0]["timing"]:
            values = [r["timing"][field] for r in rows if r["timing"][field]]
            if values:
                envelope[field] = [min(a for a, _ in values), max(b for _, b in values)]
        result.append(dict(dest=dest, shape=shape, schedule=schedule, bands=envelope,
                           poll_counts=[sorted({r["polls"][i] for r in rows}) for i in range(3)]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        if args.check and not all(passed(p) for p in packets):
            bad_rows = [(p["profile"], p["count"], p["flags"]) for p in packets if not passed(p)]
            raise ValueError(f"RSW1 failed packet checks {bad_rows}")
        if args.reciprocal:
            if len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES):
                raise ValueError("Expected two opposite profiles")
            contents = [{r["cell"]: (r["hash"], r["primer_word"], r["mem_addr"], r["dram_addr"]) for r in p["rows"]}
                        for p in packets]
            if contents[0] != contents[1]:
                raise ValueError("Reciprocal functional outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, summary=summary(packets)), indent=2))


if __name__ == "__main__":
    raise SystemExit(main())
