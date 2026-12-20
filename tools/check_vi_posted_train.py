"""Decode VWT1 and pair VI store, cache-miss, and drain intervals by opening."""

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


HEADER = struct.Struct(">29I")
ROW = struct.Struct(">43I")
STATES = ("register", "hot LW", "clean miss", "dirty miss")
WINDOWS = ("first5", "middle3", "last5", "cached", "read", "ordered")
AXES = ("visit", "writes", "state", "phase")
HOT = 1


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2462, 0, "VWT1"):
            raise ValueError("Expected the #2462 VWT1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VWT1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, expected, complete, flags, elapsed, full = h[:8]
    if (magic, version, stride) != (0x56575431, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown VWT1 packet layout")
    if mailbox is not None and mailbox["parameter"] != full:
        raise ValueError("VWT1 mailbox profile mismatch")
    phases = range(6) if full else (0, 3)
    order = list(product(range(2), range(len(STATES)), phases))
    visits = [(visit, *cell) for visit in range(2) for cell in (reversed(order) if visit else order)]
    if expected != len(visits) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid VWT1 packet length")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        key = words[:4]
        if key != visits[index]:
            raise ValueError(f"Unexpected VWT1 visit at row {index}")
        work = words[7:32]
        ri, count = work[2:8], work[12:21]
        durations = [relative(hi, lo) for lo, hi in zip(count[2:], count[3:])]
        rows.append(dict(zip(AXES, key)) | dict(
            flags=words[4], mi=words[5:7], ri=ri, beam=work[8:10], tags=work[10:12], count=count,
            actual_phase=phase(count), loaded=work[21], drain_echo=work[22], saved_tag=work[23:25],
            age=(relative(count[2], ri[1]), relative(count[2], ri[0])) if any(ri[:2]) else None,
            control=words[32], origin=words[33], sink=words[34:38], victim=words[38:42],
            vertical=words[42], **dict(zip(WINDOWS, durations))))
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags, full=bool(full),
                elapsed_count=elapsed, entry=h[8], body=h[9], feed=h[10], target=h[11], victim=h[12],
                sink=h[13], age=h[14], video=h[15:29], rows=rows)


def opening(*rows):
    if any(r["flags"] or r["age"] is None or r["actual_phase"] is None for r in rows):
        return None
    if len({(r["actual_phase"], r["ri"][2]) for r in rows}) != 1:
        return None
    lo, hi = max(r["age"][0] for r in rows), min(r["age"][1] for r in rows)
    return (lo, hi) if lo <= hi else None


def delta(a, b):
    return {key: b[key] - a[key] for key in WINDOWS}


def compare(reference, candidate):
    a = {tuple(r[k] for k in AXES): r for r in reference["rows"]}
    pairs = []
    for r in candidate["rows"]:
        key = tuple(r[k] for k in AXES)
        if key in a and (age := opening(a[key], r)) is not None:
            pairs.append(dict(zip(AXES, key)) | dict(age=age, **delta(a[key], r)))
    return pairs


def paired(report):
    all_rows = {tuple(r[k] for k in AXES): r for r in report["rows"]}
    result = {"VI minus NOP": [], "state minus hot LW": [], "interaction": []}
    phases = range(6) if report["full"] else (0, 3)
    for visit, launch, state in product(range(2), phases, range(len(STATES))):
        a, b, c, d = [all_rows.get((visit, writes, operand, launch))
                      for writes, operand in ((0, HOT), (1, HOT), (0, state), (1, state))]
        group = dict(visit=visit, phase=launch, state=state)
        if c and d and (age := opening(c, d)) is not None:
            result["VI minus NOP"].append(group | dict(age=age, **delta(c, d)))
        if state == HOT:
            continue
        for writes, x, y in ((0, a, c), (1, b, d)):
            if x and y and (age := opening(x, y)) is not None:
                result["state minus hot LW"].append(group | dict(age=age, writes=writes, **delta(x, y)))
        if all((a, b, c, d)) and (age := opening(a, b, c, d)) is not None:
            interaction = {k: (d[k] - b[k]) - (c[k] - a[k]) for k in WINDOWS}
            result["interaction"].append(group | dict(age=age, **interaction))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    for path in args.packet:
        data = decode(path.read_bytes())
        comparisons = paired(data)
        if reference is not None:
            comparisons["minus first packet"] = compare(reference, data)
        else:
            reference = data
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=comparisons)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}")
        print("arm  source     " + "".join(f"{k:>9}" for k in WINDOWS))
        for writes, state in product(range(2), range(len(STATES))):
            visits = [r for r in data["rows"] if (r["writes"], r["state"]) == (writes, state)]
            if visits:
                counts = "".join(f"{span([r[k] for r in visits]):>9}" for k in WINDOWS)
                print(f"{'VI' if writes else 'NOP':3}  {STATES[state]:10} {counts}")
        for label, pairs in comparisons.items():
            for state in range(len(STATES)):
                group = [p for p in pairs if p["state"] == state]
                if group:
                    counts = " ".join(f"{k} {span([p[k] for p in group])}" for k in WINDOWS)
                    print(f"{label}, {STATES[state]}: {counts} ({len(group)} pairs)")


if __name__ == "__main__":
    main()
