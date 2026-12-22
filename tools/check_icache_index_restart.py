"""Decode IRP1 sequential restart, I-cache tags and reciprocal timings."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_victim_prime import relative, span
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_victim_prime import relative, span
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">60I")
ROW = struct.Struct(">37I")
PHASE_ROW = struct.Struct(">38I")
SHAPES = ((12, 0, 0), (20, 0, 0), (24, 0, 0), (28, 0, 0),
          (12, 1, 0), (12, 2, 0), (12, 0, 1), (28, 0, 1))
OPERATIONS = ("sham", "disjoint", "self")
KEY = ("visit", "shape", "prime", "phase", "op")
TIMES = ("prime_count", "cycles", "redirect_count")
BAD_TAG = 16


def launch_phase(triplet, origin):
    half = relative(triplet[1], triplet[0]) - 1
    return (2 * (relative(triplet[2], origin) % 3) + half) % 6


def cycles(stamp):
    before = relative(stamp[1], stamp[0])
    after = relative(stamp[4], stamp[3])
    if (before not in (1, 2) or after not in (1, 2) or
            relative(stamp[2], stamp[0]) != 4 or relative(stamp[5], stamp[3]) != 3):
        return None
    return 2 * relative(stamp[3], stamp[2]) + after - before


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2473, 0, "IRP1"):
            raise ValueError("Expected the #2473 IRP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated IRP1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, expected, complete, flags, elapsed, phases = h[:8]
    layout = PHASE_ROW if version == 2 else ROW
    if (magic, stride) != (0x49525031, layout.size) or version not in (1, 2, 3) or phases not in (2, 6):
        raise ValueError("Unknown IRP1 packet layout")
    if mailbox is not None and mailbox["parameter"] != (phases == 6):
        raise ValueError("IRP1 mailbox profile mismatch")
    cells = [(shape, prime, phase, op, gap) for shape, op, prime, phase, gap in
             product(range(len(SHAPES)), range(3), range(2), range(0, 6, 6 // phases),
                     range(2 if version == 2 and phases == 6 else 1))]
    order = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * layout.size:
        raise ValueError("Invalid IRP1 packet length")
    rows = []
    for i, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        gap = w[-1] if version == 2 else 0
        if (*w[:5], gap) != order[i]:
            raise ValueError(f"Unexpected IRP1 visit at row {i}")
        position, route, stopped = SHAPES[w[1]]
        stamp, prime_stamp = w[22:28], w[17:20]
        origin = w[10]
        if not (w[6] & ~BAD_TAG) and (cycles(stamp) != w[5] or launch_phase(prime_stamp, origin) != w[3]):
            raise ValueError(f"Incorrect IRP1 reconstruction at row {i}")
        rows.append(dict(zip(KEY, w[:5])) | dict(
            gap=gap,
            position=position, route=route, stopped=bool(stopped), cycles=w[5], flags=w[6],
            prime_address=w[7], operand=w[8], bridge=w[9], origin=origin, edge=w[11:13],
            ri=w[13:15], beam=w[15:17], prime_stamp=prime_stamp, prime_return=w[20],
            prime_count=relative(w[20], prime_stamp[2]), prime_data=w[21], stamp=stamp,
            prime_age=(relative(prime_stamp[2], w[12]), relative(prime_stamp[2], w[11])),
            open_age=(relative(stamp[2], w[12]), relative(stamp[2], w[11])),
            open_phase=launch_phase(stamp, origin if version >= 2 and phases == 6 else 0),
            redirect=w[28:30], redirect_count=relative(w[29], w[28]),
            before=w[30:33], after=w[33:36], marker=w[36],
        ))
    addresses = ("runner", "offer", "close", "helper", "disjoint", "bridge")
    return dict(zip(addresses, h[8:14])) | dict(
        mailbox=mailbox, expected=expected, complete=complete, flags=flags, phases=phases, version=version,
        elapsed_count=elapsed, prime=h[14:16], video=h[16:60], rows=rows,
    )


def aperture(*rows, key="open_age"):
    if any(r["flags"] & ~BAD_TAG for r in rows) or len({(r["open_phase"], r["ri"][0]) for r in rows}) != 1:
        return None
    lo, hi = max(r[key][0] for r in rows), min(r[key][1] for r in rows)
    return (lo, hi) if lo <= hi else None


def difference(row, base, age):
    return {k: row[k] for k in KEY} | dict(
        base_phase=base["phase"], open_phase=row["open_phase"], age=age,
        flags=row["flags"], base_flags=base["flags"],
        **{k: row[k] - base[k] for k in TIMES},
    )


def actual_openings(packet):
    openings = {}
    for r in packet["rows"]:
        key = (r["visit"], r["shape"], r["prime"], r["op"], r["open_phase"])
        openings.setdefault(key, []).append(r)
    return openings


def contrasts(packet):
    by_actual = actual_openings(packet)
    result = {k: [] for k in ("self minus disjoint", "disjoint minus sham", "other prime minus same",
                              "uncached opcode minus cached", "stopped minus closed")}
    for r in packet["rows"]:
        visit, shape, prime, phase, op = (r[k] for k in KEY)
        if op:
            key = (visit, shape, prime, op - 1, r["open_phase"])
            for base in by_actual.get(key, ()):
                if (age := aperture(r, base)) is not None:
                    title = "self minus disjoint" if op == 2 else "disjoint minus sham"
                    result[title].append(difference(r, base, age))
                    break
        comparisons = []
        if prime:
            comparisons.append(("other prime minus same", shape, 0))
        if shape == 5:
            comparisons.append(("uncached opcode minus cached", 4, prime))
        if shape >= 6:
            comparisons.append(("stopped minus closed", (0, 3)[shape - 6], prime))
        for title, base_shape, base_prime in comparisons:
            key = (visit, base_shape, base_prime, op, r["open_phase"])
            for base in by_actual.get(key, ()):
                if (age := aperture(r, base, key="prime_age")) is not None:
                    result[title].append(difference(r, base, age))
                    break
    return result


def compare(first, second):
    keyed = actual_openings(first)
    pairs = []
    for row in second["rows"]:
        key = tuple(row[k] for k in ("visit", "shape", "prime", "op", "open_phase"))
        for base in keyed.get(key, ()):
            if (age := aperture(row, base)) is not None:
                pairs.append(difference(row, base, age))
                break
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    for path in args.packet:
        report = decode(path.read_bytes())
        signed = contrasts(report)
        pairs = compare(reference, report) if reference is not None else []
        if reference is None:
            reference = report
        if args.json:
            print(json.dumps(dict(path=str(path), **report, signed=signed, minus_first=pairs)))
            continue
        print(f"{path}: {report['complete']}/{report['expected']} flags={report['flags']:#x}")
        print("slot route stopped prime operation  helper    prime  redirect  self valid  (clocks; prime/redirect in Count)")
        for shape, prime, op in product(range(len(SHAPES)), range(2), range(3)):
            rows = [r for r in report["rows"] if (r["shape"], r["prime"], r["op"]) == (shape, prime, op)]
            if not rows:
                continue
            position, route, stopped = SHAPES[shape]
            values = " ".join(f"{span([r[k] for r in rows]):>8}" for k in TIMES)
            valid = sum((r["after"][0] & 0xc0) == 0x80 for r in rows)
            print(f"{position:4} {route:5} {stopped:7} {prime:5} {OPERATIONS[op]:9} {values} {valid:6}/{len(rows)}")
        print(f"{len(pairs)} matched openings vs first packet")
        print(", ".join(f"{k}: {len(v)}" for k, v in signed.items()))


if __name__ == "__main__":
    main()
