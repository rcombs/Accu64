#!/usr/bin/env python3
"""Decode SAC1 phase-matched SP store and PI word timing."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_ifetch_sp_copy import ARMS, PI_TIMING, aperture
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s38I")
ROW = Struct(">46I")
PROFILES = (0x74, 0x78)
GEOMETRIES = ("imem-gap0", "imem-gap1", "imem-gap2", "imem-delay", "dmem-gap0", "dmem-gap1")
COUNTS = (1, 4)
TIMING = ("outer_clocks", "entry_count", "before_pair_count", "pair_count", "after_pair_count",
          "drain_count", "return_count")


def decode_row(i, w, geometry):
    pc, phase, _, count, arm, errors, clocks = w[:7]
    opening, closing, edge, bank = w[7:10], w[10:13], w[13:15], w[15:17]
    pair_open, prime, pair_close, entry, drain, checksum, vi, done, terminal = w[17:26]
    taps = (opening[2], entry, pair_open, pair_close, terminal, drain, closing[0])
    steps = tuple(relative(b, a) for a, b in zip(taps, taps[1:]))
    ordinals = (0, *((w[43] >> shift) & 255 for shift in (24, 16, 8, 0)))
    return dict(index=i, geometry=geometry, pc=pc, phase=phase, count=count,
                arm=ARMS[arm], flags=errors, outer_clocks=clocks, open=opening, close=closing,
                edge=edge, ri=bank, prime=prime, checksum=checksum, vi=vi, done=done,
                taps=taps, sp=w[26:28], pi=w[28:30], edge_context=[w[k:k + 3] for k in (31, 34, 37, 40)],
                ordinals=ordinals, period_q8=w[44:46],
                bank_age=(relative(opening[2], edge[1]), relative(opening[2], edge[0])),
                **dict(zip(TIMING[1:], steps)))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "SAC1"):
            raise ValueError("Expected the #1457 SAC1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SAC1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, origin, hsync, ri,
     *words) = HEADER.unpack_from(data)
    status, compare, busy = words[:2], words[2:4], words[4:6]
    cart, first, page, pi_set = words[6:10]
    saved, live, restored = words[10:14], words[14:18], words[18:22]
    identity, cart_scored = words[22:27], words[27]
    plan = [(g, count, phase, arm) for g, count, phase in product(range(len(GEOMETRIES)), COUNTS, range(6))
            for arm in range(4 if g < 4 else 5)]
    if profile == PROFILES[1]:
        plan.reverse()
    if (magic != b"SAC1" or version != 1 or profile not in PROFILES or runner != 0x801EA000 or page != 512
            or expected != len(plan) or complete > expected or stride != ROW.size
            or len(data) != HEADER.size + complete * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid SAC1 header, size, or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pc, phase, address, count, arm = w[:5]
        geometry = w[30]
        if ((geometry, count, phase, arm) != plan[i] or address != cart
                or pc != (0xa4001800 if geometry < 4 else 0xa4000800)):
            raise ValueError(f"Unexpected SAC1 visit {i}")
        rows.append(decode_row(i, w, GEOMETRIES[geometry]))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                hsync=hsync, ri=ri, status=status, compare=compare, busy=busy, cart=cart, cart_first=first,
                page=page, pi_set=pi_set, pi_timing=(saved, live, restored), identity=identity,
                cart_scored=cart_scored, rows=rows, result=mailbox["result"] if mailbox else None)


def key(row):
    return tuple(row[field] for field in ("geometry", "count", "phase"))


def interaction(rows):
    arms = {r["arm"]: r for r in rows}
    alu, load, store, both = (arms[name] for name in ARMS[:4])
    return dict(
        bank_age=aperture(rows),
        load={k: load[k] - alu[k] for k in TIMING},
        store={k: store[k] - alu[k] for k in TIMING},
        excess={k: both[k] - load[k] - store[k] + alu[k] for k in TIMING},
        dependent={k: arms["copy"][k] - both[k] for k in TIMING} if "copy" in arms else None,
    )


def groups(packet):
    cells = {}
    for row in packet["rows"]:
        cells.setdefault(key(row), []).append(row)
    return cells


def check_rows(packet):
    for row in packet["rows"]:
        def expected_word(i):
            return (0x9b6239d5 if row["arm"] in ("alu", "store")
                    else 0x39a25504 + (packet["cart_first"] + i) * 0x26f)

        ri0, ri1 = row["ri"]
        lo, hi = row["period_q8"]
        quiet = relative(row["close"][2], row["edge"][0])
        if (row["flags"] or row["done"] != 1 or row["vi"] or row["prime"] != 0x9b6239d5
                or row["checksum"] != sum(map(expected_word, range(row["count"]))) & 0xffffffff
                or row["sp"][0] & 0xd != 1 or row["sp"][0] != row["sp"][1]
                or row["pi"][0] & 15 or row["pi"][0] != row["pi"][1]
                or not 384 <= row["bank_age"][0] <= row["bank_age"][1] <= 512
                or relative(row["edge"][1], row["edge"][0]) > 96
                or ri0 != ri1 or ri0 & 0x30000 != 0x30000
                or not quiet + 1 < lo // 256 - 1 or lo > hi
                or row["outer_clocks"] != cycles(row["open"] + row["close"])
                or row["phase"] != launch_phase(row["open"], packet["origin"])
                or any(row[field] > 2048 for field in TIMING[1:])):
            raise ValueError(f"SP cart row {row['index']} failed")


def check(packet):
    saved, live, restored = packet["pi_timing"]
    identity = packet["identity"]
    known = (identity[0], identity[3], identity[4]) == (0x53437632, 0x00020014, 2)
    cart = packet["cart"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"])
            or packet["status"][0] != packet["status"][1] or packet["compare"][0] != packet["compare"][1]
            or not passing_result(packet["result"]) or packet["pi_set"] != 1 or tuple(live) != PI_TIMING
            or saved != restored or not 0xb0000000 <= cart < 0xc0000000 or cart % packet["page"]
            or packet["cart_first"] >= 128 or packet["cart_scored"] != known
            or packet["hsync"] != 3093 or not (packet["ri"] & 0x20000)):
        raise ValueError(f"SAC1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    check_rows(packet)
    for cell, rows in groups(packet).items():
        if aperture(rows) is None:
            raise ValueError(f"SAC1 opening brackets do not intersect at {cell}")


def reciprocal(forward, reverse):
    if ((forward["profile"], reverse["profile"]) != PROFILES
            or forward["cart_scored"] != reverse["cart_scored"]):
        raise ValueError("Expected SAC1 forward and reverse captures with the same cartridge grade")
    for a, b in zip(forward["rows"], reversed(reverse["rows"])):
        yield dict(key=(*key(a), a["arm"]), indices=(a["index"], b["index"]), bank_age=aperture((a, b)),
                   delta={k: b[k] - a[k] for k in TIMING})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check:
            check(packet)
        packet["interactions"] = [dict(cell=cell, **interaction(rows)) for cell, rows in groups(packet).items()
                                  if len(rows) == (4 if cell[0].startswith("imem") else 5)]
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            if args.check:
                check(reverse)
            packet["reciprocal"] = list(reciprocal(packet, reverse))
            if args.check and any(r["bank_age"] is None or any(r["delta"].values())
                                  for r in packet["reciprocal"]):
                raise ValueError("SAC1 reciprocal timing or BANK opening mismatch")
        print(json.dumps(packet, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
