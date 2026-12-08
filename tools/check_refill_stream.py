#!/usr/bin/env python3
"""Decode the integrated four-word cache refill stream and signed contrasts."""

import argparse
from functools import lru_cache
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

MASK = 0xffffffff
PRIME = 0x731acb92
BASE = 0x500000
CODE = 0x1a6c00
ENABLE = 0x20000
FUNCTIONAL_FLAGS = 0x1f
TIMING_FLAGS = {32: "resident", 64: "long", 128: "short", 256: "refresh", 512: "page_order"}
BANK = 0x10000
HEADER, ROW = Struct(">42I"), Struct(">22I")
DEVICES = "control h_start v_start h_sync leap sp dp dp_start dp_end dp_current ai_len ai_status pi si mi".split()
SHAPES = (
    ("long", 0x000, 65536, False, False),
    ("short", 0x400, 256, False, False),
    ("adjacent_ordered", 0x600, 64, False, False),
    ("adjacent_interleaved", 0x600, 64, True, False),
    ("remote_ordered", 0x600, 64, False, True),
    ("remote_interleaved", 0x600, 64, True, True),
)
CASES = tuple((shape, pause, hot, spaced)
              for shape in range(len(SHAPES)) for pause, hot, spaced in product(range(2), repeat=3)
              if shape or not pause)


def elapsed(end, start):
    return (end - start) & MASK


def quiet(d):
    return ((d["control"], d["h_start"], d["v_start"], d["h_sync"], d["leap"])
            == (0, 0, 0x03ff0000, 3093, 0x0c150c15)
            and d["sp"] & 0xd == 1 and not d["dp"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3)


@lru_cache
def expected(shape, hot):
    _, start, lines, interleave, remote = SHAPES[shape]
    footprint = 256 if shape == 0 and hot else lines
    digest = 0x811c9dc5
    for i in range(lines):
        index = i % footprint
        if interleave:
            index = (index >> 1) | ((index & 1) << 5)
        address = start + index * 16 + (0x2000 if remote and index & 32 else 0)
        for lane in range(4):
            last = 0xec53af27 ^ (((address // 4 + lane) * 0x9e3779b9) & MASK)
            digest = ((digest * 33) & MASK) ^ last
    return footprint, digest, last, BASE + address


def decode(raw):
    count = 2 * len(CASES)
    if len(raw) != HEADER.size + count * ROW.size or raw[:4] != b"RFS1":
        raise ValueError("Unexpected refill stream packet size or magic")
    _, version, ready, failed, complete, tv, mem, base, code, low, high, prime, *devices = HEADER.unpack_from(raw)
    before, after = (dict(zip(DEVICES, devices[i:i + len(DEVICES)], strict=True)) for i in (0, len(DEVICES)))
    faults = []
    if (version, ready, failed & FUNCTIONAL_FLAGS, complete, tv, mem, base, code, low, high, prime) != (
            1, 1, 0, count, 1, 0x800000, BASE, CODE, 0, 0, PRIME):
        faults.append(f"Guest verdict {failed:#x}, {complete}/{count} arms, setup or guards")
    if not quiet(before) or not quiet(after) or any(before[k] != after[k] for k in ("dp_start", "dp_end", "dp_current")):
        faults.append("Device state")
    rows = {}
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, index = divmod(i, len(CASES))
        shape, pause, hot, spaced = CASES[index]
        sequence = index + 1 if visit == 0 else 2 * len(CASES) - index
        name, offset, lines, _, _ = SHAPES[shape]
        (seq, actual_shape, actual_pause, actual_hot, actual_spaced, base, distinct, work, recovered, fault,
         start, stop, digest, last, address, count_work, seed, opened, closed, ri0, ri1, ri2) = w
        if not seq:
            continue
        footprint, want_digest, want_last, terminal = expected(shape, hot)
        scope = elapsed(closed, opened)
        duration = elapsed(stop, start)
        if (seq, actual_shape, actual_pause, actual_hot, actual_spaced, base, distinct, work) != (
                sequence, shape, pause, hot, spaced, BASE + offset, footprint, lines):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: schedule or addressing")
        if (digest, last, address, count_work, seed) != (want_digest, want_last, 0x80000000 | terminal, lines, PRIME):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: signature, prime or last address")
        if (not ri0 & ENABLE or not ri2 & ENABLE or bool(ri1 & ENABLE) == bool(pause)
                or (ri0 ^ ri2) & ~BANK or (ri0 ^ ri1) & ~(BANK | ENABLE)
                or pause and (scope >= 24000 or recovered < 2109375)
                or not pause and recovered):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: refresh state or recovery")
        if not (0 < duration < 8000000 and 94 <= elapsed(start, opened) < 1024
                and elapsed(closed, stop) < 1024):
            faults.append(f"{visit}/{name}/{pause}/{hot}/{spaced}: timing brackets")
        rows[visit, shape, pause, hot, spaced] = dict(
            visit=visit, shape=name, refresh="off" if pause else "on", cache="hot" if hot else "cold",
            consumer="spaced" if spaced else "immediate", sequence=seq, fault=fault, footprint=distinct,
            lines=lines, address=base, last_address=address, signature=digest, last_word=last, prime=seed,
            count=[start, stop], ticks=duration, gate=[opened, closed], gate_ticks=scope, recovery=recovered,
            refresh_words=[ri0, ri1, ri2])
    return dict(sha256=sha256(raw).hexdigest(), rows=rows, before=before, after=after, faults=faults,
                memory=mem, region=tv, base=BASE, code=CODE, guards=[low, high], verdict=failed,
                timing_failures=[label for bit, label in TIMING_FLAGS.items() if failed & bit])


def comparisons(rows):
    def cost(visit, shape, pause, spaced):
        return rows[visit, shape, pause, 0, spaced]["ticks"] - rows[visit, shape, pause, 1, spaced]["ticks"]

    for visit, shape, pause in product(range(2), range(len(SHAPES)), range(2)):
        if not shape and pause:
            continue
        a, b = [cost(visit, shape, pause, spaced) for spaced in (0, 1)]
        yield dict(kind="refill", visit=visit, shape=SHAPES[shape][0], refresh="off" if pause else "on",
                   cold_minus_hot=[a, b], immediate_minus_spaced_refill=a - b, immediate_minus_spaced=[
                       rows[visit, shape, pause, hot, 0]["ticks"] - rows[visit, shape, pause, hot, 1]["ticks"]
                       for hot in (0, 1)])
        if pause:
            yield dict(kind="refresh", visit=visit, shape=SHAPES[shape][0], off_minus_on_refill=[
                a - cost(visit, shape, 0, 0), b - cost(visit, shape, 0, 1)])
    for visit, pause in product(range(2), repeat=2):
        adjacent, remote = (
            [cost(visit, shape + 1, pause, s) - cost(visit, shape, pause, s) for s in (0, 1)]
            for shape in (2, 4)
        )
        yield dict(kind="page_order", visit=visit, refresh="off" if pause else "on",
                   adjacent_interleaved_minus_ordered=adjacent, remote_interleaved_minus_ordered=remote,
                   remote_minus_adjacent=[r - a for a, r in zip(adjacent, remote, strict=True)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        rows = report.pop("rows")
        report["rows"] = list(rows.values())
        if len(rows) == 2 * len(CASES):
            report["contrasts"] = list(comparisons(rows))
            report["references"] = []
            for path in args.reference:
                reference = decode(path.read_bytes())
                other = reference["rows"]
                if len(other) != len(rows):
                    raise ValueError(f"Incomplete reference {path}")
                report["references"].append(dict(sha256=reference["sha256"],
                    signed=[dict(key=key, count=r["ticks"] - other[key]["ticks"]) for key, r in rows.items()]))
        print(json.dumps(report, indent=2))
        if report["faults"]:
            parser.exit(1, "\n".join(report["faults"][:12]) + "\n")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
