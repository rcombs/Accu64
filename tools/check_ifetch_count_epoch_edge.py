#!/usr/bin/env python3
"""Decode SCE1 Count epochs against an independent idle DPC witness."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct
import sys

from check_icache_index_restart import launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">57I")
ROW = Struct(">43I2i")
PROFILES = range(0x154, 0x15A)
NOP, COUNT, COMPARE = range(3)
DEPENDENT, INDEPENDENT, COPY, ALU, REPEAT = range(5)
RAM, DMEM, IMEM = range(1, 4)
CLOCK_MASK = 0xFFFFFF


def half(stamp):
    return relative(stamp[1], stamp[0]) - 1


def clocks(first, start, last, end):
    return 2 * relative(last[end], first[start]) + half(last) - half(first)


def triplet(stamp, span):
    return half(stamp) in (0, 1) and relative(stamp[2], stamp[0]) == span


def plan(profile):
    if profile < 0x158:
        target = DMEM if profile < 0x156 else IMEM
        cells = ((target, gap, phase, consumer, mode)
                 for gap, phase, consumer, mode in product(range(3), range(6), range(4), range(3)))
    else:
        cells = [(RAM, 1, phase, consumer, mode)
                 for phase, consumer, mode in product(range(6), range(4), range(3))]
        cells += [(DMEM, gap, phase, REPEAT, mode)
                  for gap, phase, mode in product(range(3), range(6), range(3))]
    order = [(pad, *cell) for pad, cell in product(range(6), cells)]
    return order[::-1] if profile & 1 else order


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SCE1 packet")
    h = HEADER.unpack_from(data)
    magic, version, profile, complete, expected, stride, flags = h[:7]
    if (magic, version) != (0x53434531, 1) or profile not in PROFILES:
        raise ValueError("Incorrect SCE1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SCE1"):
        raise ValueError("Incorrect SCE1 mailbox identity")
    order = plan(profile)
    if stride != ROW.size or complete > expected or expected != len(order) or len(data) != HEADER.size + complete * stride:
        raise ValueError("Incorrect SCE1 cell count or stride")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pad, target, gap, mode, phase, bad, origin = w[:7]
        consumer, copy, compare, cause, elapsed, epoch = w[39:]
        if (pad, target, gap, phase, consumer, mode) != order[index]:
            raise ValueError(f"Unexpected SCE1 coordinates in visit {index}")

        before = dict(open=w[25:28], close=w[28:31], value=w[31])
        after = dict(open=w[32:35], close=w[35:38], value=w[38])
        rows.append(dict(index=index, pad=pad, target=target, gap=gap, mode=mode, phase=phase,
                         flags=bad, origin=origin, open=w[7:10], close=w[10:13], bank=w[13:15],
                         ri=w[15:17], seed=w[17], prime=w[18], early=w[19], late=w[20], gpr=w[21],
                         marker=w[22], vi=w[23], done=w[24], ref=(before, after), consumer=consumer,
                         copy=copy, compare=compare, cause=cause, elapsed=elapsed, epoch=epoch))
    return dict(profile=profile, complete=complete, expected=expected, flags=flags, mailbox=box,
                original=h[7:10], restored=h[10:13], sp=h[13:15], vi=h[15:17], dpc=h[17:19],
                boot=h[19:21], saved=h[21], rows=rows)


def independent_projection(row):
    before, after = row["ref"]
    for ref in (before, after):
        if not triplet(ref["open"], 4) or not triplet(ref["close"], 3) or ref["value"] > CLOCK_MASK:
            raise ValueError(f"Invalid DPC bracket in visit {row['index']}")
    if launch_phase(before["open"], row["origin"]) != 0:
        raise ValueError(f"DPC reference changed its opening phase in visit {row['index']}")
    latency = [clocks(ref["open"], 2, ref["close"], 0) for ref in (before, after)]
    prefix = clocks(before["open"], 2, row["open"], 2)
    suffix = clocks(row["close"], 0, after["open"], 2)
    tick_delta = (after["value"] - before["value"]) & CLOCK_MASK

    # Enumerate the two observable DPC ticks per three CPU clocks.
    # A same-tick plateau is resolved by the measured read service time.
    base = 3 * (tick_delta // 2)
    values = [base + phase - prefix - suffix for phase in range(3)
              if 2 * phase // 3 == tick_delta % 2 and latency == [26, 26 - bool(phase)]]
    if len(values) != 1 or values[0] <= 0:
        raise ValueError(f"Empty independent interval in visit {row['index']}")
    return values[0], tick_delta, prefix, suffix


def score_view(packet, check):
    if check and (packet["flags"] or packet["expected"] != packet["complete"] or not packet["saved"] or
                  packet["original"][1] != packet["restored"][1] or
                  (packet["original"][2] ^ packet["restored"][2]) & 0x8000 or packet["sp"][0] != packet["sp"][1] or
                  packet["boot"][0] != packet["boot"][1] or any(packet["vi"]) or
                  packet["dpc"][0] != packet["dpc"][1]):
        raise ValueError(f"Incomplete SCE1 fixture, flags {packet['flags']:#x}")
    if check and packet["mailbox"] and not passing_result(packet["mailbox"]):
        raise ValueError(f"SCE1 guest verdict {packet['mailbox']['result']}")

    groups = defaultdict(dict)
    suffixes = defaultdict(Counter)
    for row in packet["rows"]:
        if not row["done"] or row["flags"]:
            if check:
                raise ValueError(f"Incomplete SCE1 visit {row['index']}")
            continue
        if launch_phase(row["open"], row["origin"]) != row["phase"]:
            raise ValueError(f"Incorrect subject opening in visit {row['index']}")
        duration, ticks, prefix, suffix = independent_projection(row)
        suffixes[row["pad"]][suffix] += 1
        recorded_close = (2 * relative(row["close"][0], row["seed"]) + half(row["close"])
                          if row["mode"] == COUNT else clocks(row["open"], 2, row["close"], 0))
        epoch = duration - recorded_close if row["mode"] == COUNT else -1
        if check and (suffix != 107 + row["pad"] or duration != row["elapsed"] or epoch != row["epoch"] or
                      (row["mode"] != COUNT and recorded_close != duration)):
            raise ValueError(f"Count and DPC reconciliation differs in visit {row['index']}")
        row.update(witness_ticks=ticks, prefix=prefix, suffix=suffix, recorded_close=recorded_close,
                   computed_elapsed=duration, computed_epoch=epoch)
        key = row["target"], row["gap"], row["phase"], row["consumer"]
        groups[key][row["pad"], row["mode"]] = (duration, recorded_close, epoch)

    contrasts = []
    for (target, gap, phase, consumer), cells in groups.items():
        durations = [sorted({v[0] for (_, arm), v in cells.items() if arm == mode}) for mode in range(3)]
        reset_closes = sorted({v[1] for (_, arm), v in cells.items() if arm == COUNT})
        positions = sorted({v[2] for (_, arm), v in cells.items() if arm == COUNT})
        contrasts.append(dict(target=target, gap=gap, phase=phase, consumer=consumer,
                              true_durations=durations, reset_closes=reset_closes, epoch_positions=positions))
    return dict(groups=contrasts, suffixes=suffixes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    output = {}
    try:
        for filename in args.packets:
            packet = decode(filename.read_bytes())
            packet["observations"] = score_view(packet, args.check)
            if not args.rows:
                del packet["rows"]
            output[str(filename)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(output, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
