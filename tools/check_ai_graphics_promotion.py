#!/usr/bin/env python3
"""Decode #1402 AIG1 promotion apertures and matched graphics contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">40I")
ROW = Struct(">153I")
TAPS = ("len", "full", "raw_mi_ai")
MODES = ("idle", "active")
MI_AI = 4


def ticks(end, start):
    return ((end - start + 0x80000000) & 0xffffffff) - 0x80000000


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a is not None and b is not None else None


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def compare(a, b):
    opening = [overlap(x, y) if (ma & 0x3fe) == (mb & 0x3fe) else None
               for x, y, ma, mb in zip(a["offer_age"], b["offer_age"],
                                       a["offer_beam"], b["offer_beam"], strict=True)]
    later = overlap(a["later_age"], b["later_age"]) if a["later"]["beam"] & 0x3fe == b["later"]["beam"] & 0x3fe else None
    return dict(common_offers=opening, common_later=later,
                signed_edge=subtract(a["promotion"], b["promotion"]),
                signed_later_length=a["later"]["length"] - b["later"]["length"],
                signed_later_age=subtract(a["later_age"], b["later_age"]))


def decode(raw):
    if len(raw) != HEADER.size + 12 * ROW.size:
        raise ValueError("Unexpected AIG1 packet size")
    h = HEADER.unpack_from(raw)
    (magic, count, completed, failed, rate, precision, code, color, depth, commands,
     e0, e1, e2, e3, cmd_hash, program_hash, source0, source1) = h[:18]
    release, opening, closing, later_age, rounds, guards, mi_mask, cpu_status = h[32:]
    if (magic, count, rate, precision, rounds) != (0x41494731, 12, 1520, 22, 8192) or completed > count:
        raise ValueError("Invalid AIG1 profile or completion count")
    if completed and (cpu_status & 1 or mi_mask & 4 or h[32:36] != (728000, 750000, 830976, 832000)):
        raise ValueError("AIG1 CPU interrupt state or Count gate")
    results, errors = [], []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        x = iter(words)
        visit, slot = divmod(i, 6)
        tap, mode = divmod(slot, 2)

        def take(n):
            return tuple(next(x) for _ in range(n))

        def named(names):
            return dict(zip(names.split(), take(len(names.split())), strict=True))

        def reading():
            return dict(count=take(2), **named("status length confirmed beam mi"))

        def offer():
            return dict(count=take(2), **named("target address length"), before=reading(), after=reading())

        def peer():
            return dict(count=take(2), **named("sp pc start end current status mi beam"))

        def poll():
            context = named("reg mask threshold invert deadline")
            samples = {name: dict(count=take(2), value=next(x)) for name in ("negative", "nonzero", "positive")}
            return dict(**context, **samples, polls=next(x))

        row = named("sequence failed mode tap epoch field")
        anchor = (take(2), take(2))
        offers = [offer(), offer()]
        admission_ack, released, promotion_ack = take(2), take(2), take(2)
        ack = named("admission_mi admission_mi_after promotion_mi_after")
        peers = {name: peer() for name in ("before", "after", "later", "settled")}
        edge, follow = poll(), poll()
        late, drained = reading(), reading()
        log = take(6)
        render = named("color depth background z_background guard_errors mi_after_graphics_ack")
        lo, hi = offers[0]["count"]
        epoch = row["epoch"]
        positive = edge["positive"] if edge["positive"]["count"][1] else follow["positive"]
        negative = follow["negative"] if follow["negative"]["count"][1] else edge["negative"]
        true_old = follow["nonzero"] if follow["nonzero"]["count"][1] else edge["nonzero"]
        by_first_offer = [ticks(negative["count"][0], (epoch + hi) & 0xffffffff),
                          ticks(positive["count"][1], (epoch + lo) & 0xffffffff)] if (
                              negative["count"][1] and positive["count"][1]) else None
        actual = bool(row["sequence"] and drained["count"][1])
        if row["sequence"]:
            sequence = slot + 1 if not visit else 12 - slot
            if row["sequence"] != sequence or row["mode"] != mode or row["tap"] != tap:
                errors.append(f"{i}: reciprocal visit order")
            if row["failed"]:
                errors.append(f"{i}: guest flags {row['failed']:#x}")
            if actual:
                if [(o["address"], o["length"]) for o in offers] != [(source0, 2112), (source1, 2176)]:
                    errors.append(f"{i}: descriptor address or length")
                if (render["guard_errors"] or render["mi_after_graphics_ack"] & 0x25 or
                        log != ((e0, e1, e2, e3, 4 * rounds * (rounds - 1) // 2, 0x62da) if mode else (0,) * 6)):
                    errors.append(f"{i}: graphics ledger, surface or IRQ guard")
        row.update(visit=visit, traffic=MODES[mode], observer=TAPS[tap], complete=actual, anchors=anchor, offers=offers,
                   offer_age=[[o["count"][0], o["count"][1] + ticks(anchor[1][1], anchor[1][0])]
                              for o in offers],
                   offer_beam=[o["after"]["beam"] for o in offers],
                   admission_ack=admission_ack, release=released, promotion_ack=promotion_ack, ack=ack, peers=peers,
                   primary_poll=edge, follow_poll=follow, last_old_length=true_old if tap == 0 else None,
                   first_new_length=positive if tap == 0 else None, promotion=by_first_offer,
                   later=late, later_age=[late["count"][0] - hi, late["count"][1] - lo],
                   drained=drained, producer_log=log, render=render)
        results.append(row)

    pairs = []
    for idle, active in zip(results[::2], results[1::2], strict=True):
        if idle["complete"] and active["complete"]:
            pairs.append(dict(visit=idle["visit"], observer=idle["observer"], **compare(active, idle)))
    return dict(sha256=sha256(raw).hexdigest(), completed=completed, failed=failed, errors=errors, guards=guards,
                placement=dict(cpu=code, sources=[source0, source1], color=color, depth=depth, commands=commands),
                commands=dict(ends=[e0, e1, e2, e3], hash=cmd_hash, program_hash=program_hash, rounds=rounds),
                ai=dict(rate=rate, precision=precision), mi_mask=mi_mask, cpu_status=cpu_status,
                vi=h[18:32], gates=dict(release=release, opening=opening, closing=closing, later=later_age),
                rows=results, active_minus_idle=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest arms to pass")
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    d = decode(args.packet.read_bytes())
    d["references"] = {}
    for ref in args.reference:
        other = decode(ref.read_bytes())
        d["references"][other["sha256"]] = [dict(visit=a["visit"], observer=a["observer"], traffic=a["traffic"],
                                                 **compare(a, b))
                                            for a, b in zip(d["rows"], other["rows"], strict=True)
                                            if a["complete"] and b["complete"]]
    print(json.dumps(d, indent=2))
    return bool(args.check and (d["completed"] != 12 or d["failed"] or d["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
