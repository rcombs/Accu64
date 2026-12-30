#!/usr/bin/env python3
"""Decode #559 PXR1/PXS1 and compare both terminals and recovery with PIF word timing."""

import argparse
from collections import Counter
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, clocks, delta
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">14I")
ROWS = {2: Struct(">33I"), 3: Struct(">55I")}
PXR_SEARCH_LIMITS = (128, 2048)
PXV_SELECTORS = (0x1d8, 0x1dc)


# Interrupt eligibility, in background word times. x = eligible, - = blocked,
# . = either. Only control flow matters. See docs/si.md and pif.sm5.asm
# (69dfe40b), MainLoop, CicCompareLoop and the delay/return paths.
def words(length, blocked, optional=()):
    return "".join("-" if i in blocked else "." if i in optional else "x" for i in range(length))


HEAD = words(70, (0, 1, 5, 8, 12, 21, 24, 26, 33, 38, 41, 45, 54, 57, 59, 66))
RETURN = "-xxxx"
CALL = "xx-xx"


def block(long, last):
    loops = 9 + long
    return (words(23, (13,) if long else (), (4, 9, 21))
            + words(7 * loops, (7 * loops - 1,), range(1, 7 * loops, 7))
            + ("xxx" if last else "xx-x"))


def exchange(a, b):
    blocked = [0, 1 if a else 2, 5, 9, 18, 21, 23, 30, 37, 40, 42, 51, 56, 58, 65]
    if b:
        blocked.extend((54, 70, 72))
    return words(74, blocked)


EXCHANGES = [exchange(a, b) for a, b in product(range(2), repeat=2)]


def signatures(position):
    return {int((s + RETURN)[position-28:position].replace("x", "0").replace("-", "1"), 2)
            for s in EXCHANGES}


def paths(position, distance):
    """Yield possible eligibility strings starting at the write's first candidate."""
    if position >= 75:
        first_block = 79 + len(HEAD) + 1 + len(CALL)
        if position + distance >= first_block:
            for long in (False, True):
                yield block(long, False)[position + distance - first_block:]
        else:
            yield (RETURN + HEAD)[position - 74 + distance:]
        return
    # Zero, one, two, or at least three further I/O iterations.
    # The longest observation after the seam ends in the second block.
    for long, last, following in product(range(2), repeat=3):
        rest = block(long, last) + (CALL if last else "") + block(following, False)
        for more in range(3):
            yield (RETURN + HEAD + "x" + CALL + rest)[position + distance - 74 - 77 * more:]
    for s in EXCHANGES:
        yield ("xxx" + s)[position + distance - 3 * 77 + 3:]


def compatible(path, observations):
    return len(path) >= len(observations) and all(a == "." or a == b for a, b in zip(path, observations))


def trigger(cell):
    if cell >= 18:
        return 63 + cell % 2, 8400, 1
    group = cell // 6
    dma = cell % 2
    age = ((576, 528), (528, 480), (384, 144))[group][dma]
    return 75 + (group != 0) + cell // 2 % 3, age, dma


def selector(k):
    return (169 - k, 37) if k >= 166 else ({3: 2, 4: 1}.get(k, 0), 11)


def variable_trigger(cell):
    position = 76 - cell // 6
    dma = cell % 2
    distance = 82 + cell // 2 % 3 + 76 - position
    return position, (distance + 9 - dma) * PERIOD, dma


def row_data(row, index, count, steered, variable=False, reverse=False):
    visit, age, phase, dma, flags = row[:5]
    t = row[12:]
    if variable:
        half = count // 2
        cell = half - 1 - index % half if visit else index % half
    else:
        cell = min(index, count - index - 1)
    k = max(1, age // PERIOD - 9 + (dma and phase >= PERIOD))
    target, other = t[21:23] if len(t) > 21 else (None, None)
    position = nominal = None
    offer_age, distance = age, k
    if steered:
        nominal, wanted_age, width = (variable_trigger if variable else trigger)(cell)
        if (age, dma, phase) != (wanted_age, width, 48 + visit):
            raise ValueError("Wrong PXS1 treatment")
        position = nominal
        if dma and {target, other} != signatures(nominal):
            alternate = 127 - nominal if nominal in (63, 64) else 76 if nominal == 75 else nominal - 1
            if {target, other} == signatures(alternate):
                position = alternate
                distance += nominal - alternate
                offer_age = (distance + 8) * PERIOD
    base = 27 + 30 * dma + distance
    possible = [n for n in range(3) if all(t[i] - 2 <= (base + n) * PERIOD + 24 <= t[i+1] + 2
                                         for i in (12, 14))]
    if len(possible) != 1:
        raise ValueError("Terminal intervals do not identify a common admission")
    delay, = possible
    gap = clocks(t, 0, t[3:6], 0)
    if gap != 2 * offer_age + phase or visit != ((index >= count // 2) ^ reverse):
        raise ValueError("Wrong opening or traversal")
    result = dict(visit=visit, age=age, phase=phase, dma=dma, flags=flags, clocks=gap,
                  busy=t[12:14], irq=t[14:16], distance=distance, delay=delay, slot=(base + delay) * PERIOD + 24)
    if len(t) == 21:
        return result
    target, other, start, steps, history, *returns = t[21:]
    result.update(steps=steps, history=f"{history:08x}", bank_to_first=delta(start, t[19]))
    if not steered:
        short, long = selector(k)
        recent_only = other in PXR_SEARCH_LIMITS and dma and age == 480 and phase == visit
        recent = history & ((2 << short) - 1)
        clean = not recent_only and steps >= long and not history & ((1 << min(32, long)) - 1)
        if (target != short or not (other == long or recent_only)
                or not 0 < steps < PXR_SEARCH_LIMITS[-1] or delay > 1
                or not (clean or recent == 1 << short)):
            raise ValueError("Invalid PXR1 guard history or double deferral")
        return result
    if (not 28 <= steps < 12288 or {target, other} != signatures(position)
            or (history & 0xfffffff) not in (target, other)):
        raise ValueError("Invalid PXS1 trigger")
    observations = "-" * delay + "x"
    result.update(position=position, nominal_position=nominal, offer_age=offer_age,
                  returns=[delta(tap, t[0]) for tap in returns])
    for i, dt in enumerate(result["returns"]):
        periods, residual = divmod(dt + 2, PERIOD)
        advance = periods - (base + 37 + 30 * i) - len(observations)
        if residual > 4 or advance not in range(3):
            raise ValueError(f"Off-grid recovery {i}")
        observations += "-" * advance + "x"
    if not any(compatible(path, observations) for path in paths(position, distance)):
        raise ValueError(f"Impossible write + recovery sequence {observations}")
    result["path"] = observations
    return result


def decode(raw):
    selector = None
    if raw.startswith(b"ASMB"):
        box, raw = mailbox_decode(raw)
        selector = box["parameter"]
        if box["status"] or box["id"] != 559 or box["raw_magic"] not in ("PXS1", "PXR1", "PXV1"):
            raise ValueError("Expected a #559 PIF admission mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Short PIF trace")
    magic = raw[:4]
    _, version, stride, count, expected, flags, full, elapsed, *_ = HEADER.unpack_from(raw)
    variable = magic == b"PXV1"
    steered = magic in (b"PXS1", b"PXV1")
    if (magic not in (b"PXR1", b"PXS1", b"PXV1") or version not in ROWS or stride != ROWS[version].size
            or (steered and version != 3) or expected != (24 if variable else 52 if steered else 96 if full else 40)
            or count != expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Unexpected PIF trace layout or incomplete run")
    reverse = variable and bool(ROWS[version].unpack_from(raw, HEADER.size)[0])
    if variable and selector is not None and selector != PXV_SELECTORS[reverse]:
        raise ValueError("Wrong PXV1 selector or starting order")
    rows = []
    for i, row in enumerate(ROWS[version].iter_unpack(raw[HEADER.size:])):
        try:
            rows.append(row_data(row, i, count, steered, variable, reverse))
        except ValueError as error:
            raise ValueError(f"Visit {i}: {error}") from error
    return dict(magic=magic.decode(), version=version, flags=flags, elapsed=elapsed, rows=rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="also require a passing guest verdict")
    args = parser.parse_args()
    packet = decode(args.input.read_bytes())
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print(packet["magic"], "guest flags", hex(packet["flags"]))
        for group, n in sorted(Counter((r.get("position", 0), r["distance"], r["delay"])
                                       for r in packet["rows"]).items()):
            print("position %2d  advance %3d  extra %d  visits %d" % (*group, n))
    if args.check and (packet["flags"] or any(row["flags"] for row in packet["rows"])):
        raise SystemExit("Guest reported a failure")
