"""Decode DPA1 and compare posted-store admission and the following allocation."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_victim_prime import phase, relative, span
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_victim_prime import phase, relative, span
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">30I")
ROW = struct.Struct(">48I")
FORMS = [(words, 0) for words in range(8)] + list(product((3, 4, 5), (1, 2)))
TIMES = ("predecessor", "admission", "successor")
AXES = ("visit", "words", "lead", "dirty", "phase")


def cpu_phase(count, half):
    return (2 * (count % 3) + half) % 6


def interval(a, b, ha, hb):
    return 2 * relative(b, a) + hb - ha


def clocks(stamp):
    half = relative(stamp[1], stamp[0]) - 1
    x, y, z = (relative(stamp[i + 1], stamp[i]) for i in (3, 5, 7))
    if half not in (0, 1) or relative(stamp[2], stamp[0]) != 4 or not all(h in (0, 1) for h in (x, y, z)):
        return None, None
    spans = (interval(stamp[2], stamp[3], half, x), interval(stamp[4], stamp[5], 1 - x, y),
             interval(stamp[6], stamp[7], 1 - y, z))
    phases = (cpu_phase(stamp[2], half), cpu_phase(stamp[4], 1 - x), cpu_phase(stamp[5], y),
              cpu_phase(stamp[6], 1 - y), cpu_phase(stamp[7], z))
    return spans, phases


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2464, 0, "DPA1"):
            raise ValueError("Expected the #2464 DPA1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DPA1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, expected, complete, flags, full, elapsed = h[:8]
    if (magic, version, stride) != (0x44504131, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown DPA1 packet layout")
    if mailbox is not None and mailbox["parameter"] not in (0, 1):
        raise ValueError("DPA1 mailbox profile mismatch")
    phases = range(6) if full else (0, 3)
    cells = [(words, lead, dirty, clock) for (words, lead), dirty, clock in product(FORMS, range(2), phases)]
    order = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid DPA1 packet length")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        key = w[:5]
        if key != order[i]:
            raise ValueError(f"Unexpected DPA1 visit at row {i}")
        ri, stamps = w[10:16], w[22:32]
        spans, measured_phases = clocks(stamps)
        if not w[5] and (spans != w[34:37] or phase(stamps) != key[-1]):
            raise ValueError(f"Incorrect DPA1 reconstruction at row {i}")
        age = (relative(stamps[2], ri[1]), relative(stamps[2], ri[0])) if any(ri[:2]) else None
        rows.append(dict(zip(AXES, key)) | dict(flags=w[5], mi=w[6:8], work_request=w[8:10],
            ri=ri, beam=w[16:18], tags=w[18:22], stamps=stamps, saved_tags=w[32:34],
            phases=measured_phases, age=age, **dict(zip(TIMES, w[34:37])),
            victim=w[37:39], target=w[39:41], sink=w[41:48]))
    addresses = ("code", "predecessor_pc", "posted_pc", "successor_pc", "target", "victim", "sink", "age")
    return dict(zip(addresses, h[8:16])) | dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags,
        full=bool(full), elapsed_count=elapsed, video=h[16:30], rows=rows)


def opening(*rows):
    if any(r["flags"] or r["age"] is None or r["phases"] is None for r in rows):
        return None
    if len({(r["phases"][0], r["ri"][2]) for r in rows}) != 1:
        return None
    lo, hi = max(r["age"][0] for r in rows), min(r["age"][1] for r in rows)
    return (lo, hi) if lo <= hi else None


def compare(a, b):
    keyed = {tuple(r[k] for k in AXES): r for r in a["rows"]}
    pairs = []
    for r in b["rows"]:
        key = tuple(r[k] for k in AXES)
        old = keyed.get(key)
        if old is not None and (age := opening(old, r)) is not None:
            pairs.append(dict(zip(AXES, key)) | dict(age=age, **{k: r[k] - old[k] for k in TIMES}))
    return pairs


def paired(packet):
    rows = {tuple(r[k] for k in AXES): r for r in packet["rows"]}
    result = {"additional word": [], "shift minus leading zero": [], "stores minus NOP": [], "dirty interaction": []}
    phases = range(6) if packet["full"] else (0, 3)
    for visit, clock, (words, lead) in product(range(2), phases, FORMS):
        pair = [rows.get((visit, words, lead, dirty, clock)) for dirty in range(2)]
        sham = [rows.get((visit, 0, 0, dirty, clock)) for dirty in range(2)]
        key = dict(visit=visit, words=words, lead=lead, phase=clock)
        for dirty, r in enumerate(pair):
            if r is None:
                continue
            comparisons = [("stores minus NOP", sham[dirty])]
            if lead:
                comparisons.append(("shift minus leading zero", rows.get((visit, words, 0, dirty, clock))))
            elif words:
                comparisons.append(("additional word", rows.get((visit, words - 1, 0, dirty, clock))))
            for what, earlier in comparisons:
                if earlier and (age := opening(earlier, r)) is not None:
                    result[what].append(key | dict(dirty=dirty, age=age, **{k: r[k] - earlier[k] for k in TIMES}))
        if all(pair + sham) and (age := opening(*pair, *sham)) is not None:
            result["dirty interaction"].append(key | dict(age=age,
                **{k: (pair[1][k] - sham[1][k]) - (pair[0][k] - sham[0][k]) for k in TIMES}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    for path in args.packet:
        data = decode(path.read_bytes())
        signs = paired(data)
        pairs = compare(reference, data) if reference is not None else []
        if reference is None:
            reference = data
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=signs, minus_first=pairs)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}")
        print("words lead  victim  predecessor   admission  successor  (CPU clocks)")
        for (words, lead), dirty in product(FORMS, range(2)):
            rows = [r for r in data["rows"] if (r["words"], r["lead"], r["dirty"]) == (words, lead, dirty)]
            if rows:
                numbers = "".join(f"{span([r[k] for r in rows]):>11}" for k in TIMES)
                print(f"{words:5} {lead:4}  {'dirty' if dirty else 'clean':6} {numbers}")
        print(f"{len(pairs)} matched openings vs first packet")


if __name__ == "__main__":
    main()
