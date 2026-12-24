#!/usr/bin/env python3
"""Decode CPD1's original COP1 pack body with refresh-gated prefixes."""

from argparse import ArgumentParser
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s16I")
ROW = Struct(">39I")
LEGACY_HEADER = Struct(">4s3I")
LEGACY_ROW = Struct(">14I")
LENGTHS = (1, 2, 4, 8, 64)
LEADS = (192, 2760)
STATES = (1, 2, 3)
HOT, CLEAN, DIRTY = STATES


def schedule(profile):
    compact = profile == 3
    cells = tuple(product(LEADS[:1] if compact else LEADS, (1, 8) if compact else LENGTHS,
                          range(6), range(2), STATES))
    for visit in range(1 if compact else 2):
        reverse = bool(visit) != (profile == 2)
        yield from ((visit, *cell) for cell in (reversed(cells) if reverse else cells))


def unpack_trial(words):
    state, slot, count, hashed, fcsr, bad, phase, clocks, *stamps = words
    return dict(state=state, schedule=slot, count=count, hash=hashed, fcsr=fcsr,
                bad=bad, phase=phase, clocks=clocks, stamps=stamps)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 796 or mailbox["status"]:
            raise ValueError("expected a #796 scope mailbox")
    if data.startswith(b"CPK1"):
        if len(data) != LEGACY_HEADER.size + 48 * LEGACY_ROW.size:
            raise ValueError("incorrect CPK1 length")
        magic, version, origin, count = LEGACY_HEADER.unpack_from(data)
        if version != 1 or count > 48 or (mailbox and mailbox["parameter"]):
            raise ValueError("incorrect CPK1 header")
        trials = [unpack_trial(words) for words in LEGACY_ROW.iter_unpack(data[LEGACY_HEADER.size:])][:count]
        return dict(magic=magic.decode(), version=version, complete=count, expected=48,
                    origin=origin, mailbox=mailbox, trials=trials)
    if len(data) < HEADER.size:
        raise ValueError("truncated CPD1")
    (magic, version, profile, expected, count, flags, elapsed, origin, target, donor,
     code, tight, spaced, busy_before, busy_after, ai_before, ai_after) = HEADER.unpack_from(data)
    if (magic, version) != (b"CPD1", 1) or profile not in (1, 2, 3):
        raise ValueError("incorrect CPD1 layout")
    plan = list(schedule(profile))
    if (len(plan) != expected or count > expected or len(data) != HEADER.size + count * ROW.size
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect CPD1 schedule or packet length")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = unpack_trial(w[:14])
        visit, length, clock_origin, lead, done, lo, hi, before, after, prime, fcsr = w[14:25]
        if (visit, lead, length, r["phase"], r["schedule"], r["state"]) != plan[i]:
            raise ValueError(f"incorrect CPD1 visit at row {i}")
        if done and not r["bad"] and (clock_origin != origin or fcsr != r["fcsr"] or w[25:31] != tuple(r["stamps"])
                or cycles(r["stamps"]) != r["clocks"] or launch_phase(r["stamps"][:3], origin) != r["phase"]):
            raise ValueError(f"inconsistent CPD1 clocks at row {i}")
        half = r["phase"] & 1
        opening, close = r["stamps"][2:4]
        r.update(index=i, visit=visit, rows=length, lead=lead, done=done, ri=[before, after],
                 bank_edge=[lo, hi], prime=prime, tags_before=w[31:35], tags_after=w[35:39],
                 opening_age=[2 * relative(opening, hi) + half, 2 * relative(opening, lo) + half + 1],
                 close_age=[2 * relative(close, hi) + (relative(r["stamps"][4], close) - 1),
                            2 * relative(close, lo) + relative(r["stamps"][4], close)])
        rows.append(r)
    return dict(magic="CPD1", version=version, profile=profile, expected=expected, complete=count,
                flags=flags, elapsed=elapsed, origin=origin, target=target, donor=donor, code=code,
                body=[tight, spaced], busy=[busy_before, busy_after], ai=[ai_before, ai_after],
                mailbox=mailbox, trials=rows)


def intersection(windows):
    return [max(w[0] for w in windows), min(w[1] for w in windows)]


def contrasts(packet):
    rows = {(r["visit"], r["lead"], r["rows"], r["phase"], r["schedule"], r["state"]): r
            for r in packet["trials"] if r["done"] and not r["bad"]}
    for key, clean in rows.items():
        if clean["state"] != CLEAN:
            continue
        visit, lead, n, phase, slot, _ = key
        hot = rows.get((*key[:-1], HOT))
        dirty = rows.get((*key[:-1], DIRTY))
        if not hot or not dirty:
            continue
        lo, hi = intersection([r["opening_age"] for r in (hot, clean, dirty)])
        yield dict(visit=visit, lead=lead, rows=n, phase=phase, schedule=slot,
                   hot=hot["clocks"], clean=clean["clocks"], dirty=dirty["clocks"],
                   dirty_minus_clean=dirty["clocks"] - clean["clocks"],
                   opening_age=[lo, hi], matched=lo <= hi,
                   indices=[hot["index"], clean["index"], dirty["index"]])


def check(p):
    if p["complete"] != p["expected"] or p.get("flags") or any(r["bad"] for r in p["trials"]):
        failed = [(i, r["bad"]) for i, r in enumerate(p["trials"]) if r["bad"]]
        raise ValueError(f"incomplete or invalid #796 packet, flags {p.get('flags')}, failing visits {failed[:12]}")
    if p["mailbox"]:
        kind, value, lo, hi = p["mailbox"]["result"]
        if kind not in (1, 8) or not relative(lo, 0) <= relative(value, 0) <= relative(hi, 0):
            raise ValueError("#796 guest verdict failed")
    if p["magic"] == "CPD1" and not all(x["matched"] for x in contrasts(p)):
        raise ValueError("unmatched CPD1 openings")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if p["magic"] == "CPD1":
            p["contrasts"] = list(contrasts(p))
        print(json.dumps(p))
        if args.check:
            check(p)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
