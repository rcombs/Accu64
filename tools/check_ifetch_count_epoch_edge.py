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
SWEEP_ROW = Struct(">43I2i3I")
PROFILES = range(0x154, 0x15A)
SWEEP_PROFILES = range(0x166, 0x16E)
SWEEP_GAPS = ((0, 0), (1, 0), (2, 0), (4, 0), (1, 1), (1, 2), (1, 4))
NOP, COUNT, COMPARE = range(3)
DEPENDENT, INDEPENDENT, COPY, ALU, REPEAT = range(5)
WARM, RAM, DMEM, IMEM = range(4)
CLOCK_MASK = 0xFFFFFF
LEDGER_SENTINEL = 0xBE5819F3
PRIME_WORD = 0x9B6239D5


def half(stamp):
    return relative(stamp[1], stamp[0]) - 1


def clocks(first, start, last, end):
    return 2 * relative(last[end], first[start]) + half(last) - half(first)


def triplet(stamp, span):
    return half(stamp) in (0, 1) and relative(stamp[2], stamp[0]) == span


def plan(profile):
    if profile in SWEEP_PROFILES:
        target = WARM if profile >= 0x16C else RAM
        cells = [(target, gap, phase, consumer, mode, after, dest)
                 for (gap, after), dest, phase, consumer, mode
                 in product(SWEEP_GAPS, (2, 6), range(6), range(4), range(3))]
        order = [(index // (len(cells) // 6), *cell) for index, cell in enumerate(cells)]
        return order[::-1] if profile & 1 else order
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


def decode_witness(w, index):
    pad, target, gap, mode, phase, bad, origin = w[:7]
    consumer, copy, compare, cause, elapsed, epoch = w[39:45]
    before = dict(open=w[25:28], close=w[28:31], value=w[31])
    after = dict(open=w[32:35], close=w[35:38], value=w[38])
    return dict(index=index, pad=pad, target=target, gap=gap, mode=mode, phase=phase,
                flags=bad, origin=origin, open=w[7:10], close=w[10:13], bank=w[13:15],
                ri=w[15:17], seed=w[17], prime=w[18], early=w[19], late=w[20], gpr=w[21],
                marker=w[22], vi=w[23], done=w[24], ref=(before, after), consumer=consumer,
                copy=copy, compare=compare, cause=cause, elapsed=elapsed, epoch=epoch)


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SCE1 packet")
    h = HEADER.unpack_from(data)
    magic, version, profile, complete, expected, stride, flags = h[:7]
    if magic != 0x53434531 or not (version == 1 and profile in PROFILES or
                                    version == 2 and profile in SWEEP_PROFILES):
        raise ValueError("Incorrect SCE1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SCE1"):
        raise ValueError("Incorrect SCE1 mailbox identity")
    order = plan(profile)
    layout = SWEEP_ROW if version == 2 else ROW
    if stride != layout.size or complete > expected or expected != len(order) or len(data) != HEADER.size + complete * stride:
        raise ValueError("Incorrect SCE1 cell count or stride")

    rows = []
    for index, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        row = decode_witness(w, index)
        coordinates = tuple(row[k] for k in ("pad", "target", "gap", "phase", "consumer", "mode"))
        if version == 2:
            coordinates += w[45:47]
        if coordinates != order[index]:
            raise ValueError(f"Unexpected SCE1 coordinates in visit {index}")

        if version == 2:
            row.update(after_read=w[45], destination=w[46], publication=w[47])
        rows.append(row)
    return dict(version=version, profile=profile, complete=complete, expected=expected, flags=flags, mailbox=box,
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


def sweep_expected(row):
    gap, mode, consumer = row["gap"], row["mode"], row["consumer"]
    parity = half(row["open"])
    dependent = consumer in (DEPENDENT, COPY)
    adjacent = dependent and not row["after_read"]
    reset = mode == COUNT
    control = mode != NOP
    after_write = max(0, gap - 1)
    if row["target"] == WARM:
        duration = 23 + adjacent + control
        epoch = 7 + (gap == 0 and adjacent)
        forwarded = after_write // 2 if reset else (5 + gap + control + parity) // 2
        held = (after_write + adjacent) // 2 if reset else (5 + gap + control + adjacent + parity) // 2
        remaining = 8
    else:
        slot = row["phase"] % 3
        duration = (642 if consumer < COPY else 636) - slot
        if control and adjacent and gap >= 2:
            duration += 3
        if not control and not adjacent:
            duration -= 3
        epoch = 138 - slot + (gap == 0 and adjacent)
        first = 103 + gap * 33 - slot
        hold = 34 if adjacent else 32
        if mode == COMPARE:
            first += min(3, gap + 1)
            if gap < 2:
                hold += 1 if not adjacent else -(gap == 1)
        forwarded = (after_write * 33 + 1) // 2 if reset else (first + parity) // 2
        held = gap * 33 // 2 + (gap >= 2 and adjacent) if reset else (first + hold + parity) // 2
        remaining = 168
    publication = (duration - remaining - (epoch if reset else -parity)) // 2
    early = (forwarded if adjacent else held) if dependent else None
    return duration, epoch if reset else -1, early, held, publication


def sweep_observed(row):
    base = row["seed"] if row["mode"] == COUNT else row["open"][2]
    early = row["early"] if row["consumer"] == DEPENDENT else row["copy"] if row["consumer"] == COPY else None
    return (row["computed_elapsed"], row["computed_epoch"], None if early is None else relative(early, base),
            relative(row["gpr"], base), relative(row["publication"], base))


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
        if packet["version"] == 2:
            if check:
                expected_store = PRIME_WORD if row["consumer"] == INDEPENDENT else LEDGER_SENTINEL
                if (row["gpr"] != row["late"] or row["prime"] != PRIME_WORD or
                        (row["consumer"] != DEPENDENT and row["early"] != expected_store)):
                    raise ValueError(f"SCE1 store or held GPR differs in visit {row['index']}")
                if sweep_observed(row) != sweep_expected(row):
                    raise ValueError(f"SCE1 elapsed and publication tuple differs in visit {row['index']}")
            key += (row["after_read"], row["destination"])
        groups[key][row["pad"], row["mode"]] = (duration, recorded_close, epoch)

    contrasts = []
    for (target, gap, phase, consumer, *extra), cells in groups.items():
        durations = [sorted({v[0] for (_, arm), v in cells.items() if arm == mode}) for mode in range(3)]
        reset_closes = sorted({v[1] for (_, arm), v in cells.items() if arm == COUNT})
        positions = sorted({v[2] for (_, arm), v in cells.items() if arm == COUNT})
        contrasts.append(dict(target=target, gap=gap, phase=phase, consumer=consumer,
                              true_durations=durations, reset_closes=reset_closes, epoch_positions=positions))
        if extra:
            contrasts[-1].update(after_read=extra[0], destination=extra[1])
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
