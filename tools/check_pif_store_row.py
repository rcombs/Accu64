#!/usr/bin/env python3
"""Decode the #1286 PWR1 guarded row-prime and PIF store scopes."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_pif_sp_store import MARK, MASK, PI_SWEEP_BYTES, RDRAM, between, half, pi_sweep, valid
from scope_mailbox import decode as decode_mailbox

PRIMES = ("same-read", "conflict-read", "conflict-write", "other-read")
AREAS = (1, 2, 2, 3)
ADDRESSES = (0xA0420100, 0xA0420140, 0xA0420900, 0xA0520100)
PHASES = 6
CUTS = tuple((slot, 0) for slot in range(-1, 6)) + tuple((0, gap) for gap in (*range(2, 17, 2), 32, 64, 128))
PROFILES = (0x0F, 0x10)
HEAD = Struct(">4s61I")
HEADER_BYTES = HEAD.size + 2 * PI_SWEEP_BYTES
ROW = Struct(">IIii45I")


def cases(version):
    cuts = CUTS if version >= 2 else tuple((s, g) for s, g in CUTS if not 0 < g < 16)
    gaps = {1: (), 2: (0, 8, 16, 64), 3: (0, 4, 8, 10, 14, 16, 64)}.get(version, ())
    followers = tuple((0, gap, arm) for gap in gaps for arm in ("ram-nop", "ram-store"))
    plan = (*((s, g, a) for s, g in cuts for a in ("nop", "store")), (0, 0, "read"), *followers)
    return tuple((prime, slot, gap, arm, phase)
                 for prime in PRIMES for slot, gap, arm in plan for phase in range(PHASES))


def words(area):
    return tuple(seed ^ (area << 24) for seed in RDRAM)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1286, "PWR1"):
            raise ValueError("Expected a completed #1286 PWR1 mailbox")
    if len(data) < HEADER_BYTES:
        raise ValueError("Truncated PWR1 header")
    magic, version, profile, count, flags, duration, stride, code, first, second, close = HEAD.unpack_from(data)[:11]
    plan = cases(version)
    if (magic != b"PWR1" or version not in (1, 2, 3) or profile not in PROFILES or stride != ROW.size
            or count > len(plan) or len(data) != HEADER_BYTES + count * stride
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect PWR1 layout or selector")
    head = HEAD.unpack_from(data)
    origin, window, ram = head[11:13], head[13:16], head[16:18]
    before, after = head[18:26], head[26:34]
    addresses, original, restored = head[34:38], head[38:50], head[50:62]
    pi = [pi_sweep(data[start:start + PI_SWEEP_BYTES], origin[i])
          for i, start in enumerate(range(HEAD.size, HEADER_BYTES, PI_SWEEP_BYTES))]
    first_anchor = None
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER_BYTES:])):
        cell, errors, clocks, contrast, pre, pre_mi, quiet = raw[:7]
        if cell != (len(plan) - 1 - i if profile == PROFILES[1] else i):
            raise ValueError(f"Unexpected PWR1 cell {cell} at row {i}")
        prime, slot, gap, arm, phase = plan[cell]
        area = AREAS[PRIMES.index(prime)]
        witness = arm == "read"
        follower = arm.startswith("ram-")
        store = arm in ("store", "ram-store")
        dirty = prime == "conflict-write"
        anchor_open, anchor_close, anchor_value = raw[7:10], raw[10:13], raw[13]
        opening, closing = raw[14:17], raw[17:20]
        used, beam, first_value, second_value, post, post_mi, end = raw[20:27]
        line0, line1, ri_before, ri_start, ri_after, ri_end, odd = raw[27:34]
        prime_addr, base_word, prime_word = raw[34:37]
        contents = raw[37:]
        expected = tuple(MARK if word == 1 and (area_index == 0 and store or area_index == area and dirty)
                         else value for area_index in range(len(ADDRESSES)) for word, value in enumerate(words(area_index)))
        if first_anchor is None:
            first_anchor = anchor_close
        residue = (2 * ((anchor_close[0] - origin[0]) & MASK) + half(anchor_close)) % 3
        phase_ok = (all(map(valid, (anchor_open, anchor_close, opening, closing)))
                    and between(anchor_close, 0, opening, 2) == 1151 + phase and odd == phase % 2
                    and ((anchor_open[2] - quiet) & MASK) >= 8192
                    and between(anchor_open, 2, anchor_close, 0) >= 1957
                    and ((anchor_close[0] - anchor_open[2]) & MASK) <= 2048
                    and ((closing[0] - opening[2]) & MASK) <= 1024
                    and ((end - closing[2]) & MASK) <= 512 and between(opening, 2, closing, 0) == clocks
                    and between(first_anchor, 0, anchor_close, 0) % 96 == 0)
        clear = (0 < ((line1 - line0) & MASK) <= 48 and 256 <= ((ri_start - line1) & MASK) <= 272
                 and ((ri_end - line0) & MASK) <= 2979 - 128 and ((ri_end - closing[2]) & MASK) <= 128
                 and ri_before == ri_after and ri_before & 0x20000 and 64 <= beam <= 480)
        state = (pre == post == before[0] and pre_mi & 3 == post_mi & 3 == before[1])
        payload = (first_value == (RDRAM[1] if witness else 0) and second_value == (RDRAM[2] if follower else 0)
                   and used == (witness or follower)
                   and anchor_value == ram[0] and base_word == RDRAM[0] and prime_addr == addresses[area] + 4
                   and prime_word == (MARK if dirty else words(area)[1]) and contents == expected)
        rows.append(dict(cell=cell, prime=prime, slot=slot, gap=gap, arm=arm, phase=phase, flags=errors, clocks=clocks,
                         contrast=contrast, residue=residue, anchor_open=anchor_open, anchor_close=anchor_close,
                         opening=opening, closing=closing, line=(line0, line1), beam=beam,
                         ri=(ri_before, ri_after), ri_age=((ri_start - line1) & MASK, (ri_end - line0) & MASK),
                         prime_addr=prime_addr, prime_word=prime_word, base_word=base_word, words=contents,
                         si=(pre, post), mi=(pre_mi, post_mi), witness=(first_value, second_value, used),
                         phase_ok=phase_ok, clear=bool(clear), state=state, payload=payload))
    return dict(version=version, profile=profile, count=count, flags=flags, duration=duration,
                code=code, first=first, second=second,
                close=close, origin=origin, window=window, ram=ram, before=before, after=after, addresses=addresses,
                original=original, restored=restored, pi=pi, mailbox=mailbox, rows=rows)


def check(packet):
    if (packet["count"] != len(cases(packet["version"])) or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"PWR1 profile {packet['profile']:#x} count {packet['count']} flags {packet['flags']:#x}")
    if ((packet["code"], packet["first"], packet["second"], packet["close"]) != (
            0x8020F000, 0x8020F188, 0x8020F1A4, 0x8020F1B0)
            or packet["window"] != (3093, 0, 0x03FF0000) or packet["addresses"] != ADDRESSES
            or packet["original"] != packet["restored"] or packet["before"] != packet["after"]
            or packet["ram"][0] != packet["ram"][1]
            or ((packet["origin"][1] - packet["origin"][0]) & MASK) % 3
            or not all(s["ok"] for p in packet["pi"] for s in p["rows"])):
        raise ValueError("PWR1 layout, phase witnesses or restoration failed")
    visits = {r["cell"]: r for r in packet["rows"]}
    bad = []
    for cell, r in visits.items():
        base = visits[cell - PHASES] if r["arm"] in ("store", "ram-store") else r
        if (r["flags"] or not all(r[k] for k in ("phase_ok", "clear", "state", "payload"))
                or r["contrast"] != r["clocks"] - base["clocks"]):
            bad.append(cell)
    if bad:
        raise ValueError(f"Invalid PWR1 visits: {bad[:8]}")


def outcomes(packet):
    return {r["cell"]: (r["words"], r["prime_word"], r["witness"]) for r in packet["rows"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal and (len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES)
                                or outcomes(packets[0]) != outcomes(packets[1])):
            raise ValueError("PWR1 reciprocal functional outcomes differ")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
