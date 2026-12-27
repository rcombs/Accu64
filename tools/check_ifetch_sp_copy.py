#!/usr/bin/env python3
"""Decode SCS1 loop slopes and load/store interactions for the same SP phase."""

import argparse
from fractions import Fraction
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s30I")
IDENTITY = Struct(">6I")
ROW = Struct(">30I")
PROFILES = (0x44, 0x48)
PCS = (0xA4000800, 0xA4001800)
COUNTS = (1, 4, 16, 64)
ARMS = ("alu", "load", "store", "independent", "copy")
METRICS = ("entry_count", "body_count", "drain_count", "return_count", "outer_clocks")
DMEM, DEST = 0xA4000200, 0xA4000400
PI_TIMING = (0x40, 0x12, 7, 3)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "SCS1"):
            raise ValueError("Expected the #1457 SCS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SCS1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, origin,
     source, dest, cart, cart_first, page, pi_set, *words) = HEADER.unpack_from(data)
    saved, live, restored = words[:4], words[4:8], words[8:12]
    busy, compare = words[12:14], words[14:16]
    row_offset = HEADER.size + (IDENTITY.size if version == 2 else 0)
    plan = list(product(PCS, (source, cart), range(6), COUNTS, range(len(ARMS))))
    if profile == PROFILES[1]:
        plan.reverse()
    if (magic != b"SCS1" or version not in (1, 2) or profile not in PROFILES
            or (runner, source, dest, page) != (0x801EA000, DMEM, DEST, 512)
            or expected != len(plan) or complete > expected or stride != ROW.size
            or len(data) != row_offset + complete * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid SCS1 header, size, or selector")
    identity = IDENTITY.unpack_from(data, HEADER.size) if version == 2 else None

    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[row_offset:])):
        pc, address, phase, count, arm = w[0], w[2], w[1], w[3], w[4]
        if (pc, address, phase, count, arm) != plan[index]:
            raise ValueError(f"Unexpected SCS1 visit {index}")
        opening, closing, edge, ri = w[7:10], w[10:13], w[13:15], w[15:17]
        seed, prime, ledger, entry, drain, checksum, vi, done, terminal = w[17:26]
        arm = ARMS[arm]
        rows.append(dict(index=index, pc=pc, source=address, phase=phase, count=count, arm=arm,
                         flags=w[5], outer_clocks=w[6], open=opening, close=closing, edge=edge, ri=ri,
                         seed=seed, prime=prime, ledger=ledger, entry=entry, terminal=terminal, drain=drain,
                         checksum=checksum, vi=vi, done=done, sp=w[26:28], pi=w[28:30],
                         entry_count=relative(entry, opening[2]), body_count=relative(terminal, entry),
                         drain_count=relative(drain, terminal), return_count=relative(closing[0], drain),
                         bank_age=(relative(opening[2], edge[1]), relative(opening[2], edge[0])),
                         cart_page_crossings=((address + 4 * count - 1) // page - address // page
                                              if address == cart and arm not in ("alu", "store") else 0)))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                origin=origin, cart=cart, cart_first=cart_first, page=page, pi_set=pi_set,
                pi_timing=(saved, live, restored), busy=busy, compare=compare, rows=rows,
                cart_identity=dict(zip(("signature", "usb_status", "hardware_revision", "firmware_version",
                                        "firmware_revision"), identity[:5])) if identity else None,
                cart_scored=bool(identity and identity[5]),
                result=mailbox["result"] if mailbox else None)


def aperture(rows):
    lo = max(r["bank_age"][0] for r in rows)
    hi = min(r["bank_age"][1] for r in rows)
    return [lo, hi] if lo <= hi and len({r["ri"][0] for r in rows}) == 1 else None


def check(packet):
    saved, live, restored = packet["pi_timing"]
    cart = packet["cart"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"])
            or packet["compare"][0] != packet["compare"][1] or not passing_result(packet["result"])
            or not packet["pi_set"] or tuple(live) != PI_TIMING or saved != restored
            or not 0xB0000000 <= cart < 0xC0000000 or cart % packet["page"]):
        raise ValueError(f"SCS1 incomplete or rejected by ROM, flags {packet['flags']:#x}")

    for r in packet["rows"]:
        checksum = 0
        for i in range(r["count"]):
            if r["arm"] in ("alu", "store"):
                word = 0x9b6239d5
            elif r["source"] == DMEM:
                word = 0x5f217f64 ^ ((i + 1) * 0x183d)
            else:
                word = 0x39a25504 + (packet["cart_first"] + i) * 0x26f
            checksum += word
        ri0, ri1 = r["ri"]
        if (r["flags"] or r["done"] != 1 or r["vi"] or r["checksum"] != (checksum & 0xffffffff)
                or r["seed"] != r["count"] or r["prime"] != 0x9b6239d5 or r["ledger"] != 0xbe5819f3
                or r["sp"][0] != r["sp"][1] or r["sp"][0] & 0xd != 1 or r["pi"][0] != r["pi"][1]
                or not 384 <= r["bank_age"][0] <= r["bank_age"][1] <= 512
                or ((r["edge"][1] - r["edge"][0]) & 0xffffffff) > 96
                or (ri0 ^ ri1) & ~0x10000 or ri0 & 0x30000 != 0x30000
                or r["outer_clocks"] != cycles(r["open"] + r["close"])
                or r["phase"] != launch_phase(r["open"], packet["origin"])):
            raise ValueError(f"SCS1 row {r['index']} failed")
    for i in range(0, packet["complete"], len(ARMS)):
        if aperture(packet["rows"][i:i + len(ARMS)]) is None:
            raise ValueError(f"SCS1 opening brackets do not intersect at group {i}")


def measure(rows):
    points = {(r["pc"], r["source"], r["phase"], r["count"], r["arm"]): r
              for r in rows if r["done"]}
    slopes, interactions = [], []
    for pc, source, phase in sorted({key[:3] for key in points}):
        for arm in ARMS:
            cuts = [points.get((pc, source, phase, count, arm)) for count in COUNTS]
            if None in cuts:
                continue
            metrics = {}
            phase_zero = [points.get((pc, source, 0, count, arm)) for count in COUNTS]
            for name in METRICS:
                y = [r[name] for r in cuts]
                steady = Fraction(y[3] - y[2], COUNTS[3] - COUNTS[2])
                intercept = y[2] - COUNTS[2] * steady
                short_slope = Fraction(y[2] - y[1], COUNTS[2] - COUNTS[1])
                short_intercept = y[1] - COUNTS[1] * short_slope
                metrics[name] = dict(values=y, increments=[b - a for a, b in zip(y, y[1:])],
                                     last_interval_per_iteration=str(steady), intercept=str(intercept),
                                     residuals=[str(value - intercept - count * steady)
                                                for count, value in zip(COUNTS, y)],
                                     short_interval_per_iteration=str(short_slope),
                                     short_intercept=str(short_intercept),
                                     final_residual_from_short_fit=str(y[3] - short_intercept - COUNTS[3] * short_slope))
                if None not in phase_zero:
                    metrics[name]["phase_zero_delta"] = [value - r[name] for value, r in zip(y, phase_zero)]
            slopes.append(dict(pc=pc, source=source, phase=phase, arm=arm, bank_age=aperture(cuts),
                               indices=[r["index"] for r in cuts], metrics=metrics))
        for count in COUNTS:
            arms = [points.get((pc, source, phase, count, arm)) for arm in ARMS]
            if None in arms:
                continue
            alu, load, store, both, copy = arms
            interactions.append(dict(pc=pc, source=source, phase=phase, count=count,
                                     bank_age=aperture(arms), indices=[r["index"] for r in arms],
                                     load_excess={k: load[k] - alu[k] for k in METRICS},
                                     store_excess={k: store[k] - alu[k] for k in METRICS},
                                     load_store_interaction={k: both[k] - load[k] - store[k] + alu[k]
                                                             for k in METRICS},
                                     dependent_excess={k: copy[k] - both[k] for k in METRICS}))
    return slopes, interactions


def reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) != PROFILES or forward["version"] != reverse["version"]:
        raise ValueError("Expected the SCS1 forward and reverse orders of the same version")
    def key(r):
        return tuple(r[field] for field in ("pc", "source", "phase", "count", "arm"))

    prior = {key(r): r for r in forward["rows"] if r["done"]}
    for r in reverse["rows"]:
        old = prior.get(key(r))
        if old is not None and r["done"]:
            yield dict(indices=[old["index"], r["index"]], key=key(r), bank_age=aperture((old, r)),
                       delta={name: r[name] - old[name] for name in METRICS})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["slopes"], report["interactions"] = measure(report["rows"])
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            report["reciprocal"] = list(reciprocal(report, reverse))
            if args.check:
                check(reverse)
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
