#!/usr/bin/env python3
"""Decode fixed-layout LW/LWC1/LWC1 cache triples and pair their Count timings."""

import argparse
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct, error

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">20I")
ROW = Struct(">241I")
REGISTERS = ("status", "cause", "mi", "mi_mask", "busy", "ai_status", "vi_control", "vi_current", "ri")
STATES = ("resident", "clean", "one-dirty", "all-dirty")
ORDERS = ("ascending", "descending")
VIDEO = ("empty", "visible")
RECORDS, STRIDE, LINE, TOUCHES = 32, 80, 16, 3
WORD_MASK = 0xFFFFFFFF


def elapsed(a, b):
    return (a - b) & WORD_MASK


def cohort_key(r):
    return tuple(r[key] for key in ("visit", "video", "order", "cache"))


def schedule():
    arms = [(vi, direction, cache_state) for vi in VIDEO for direction in ORDERS for cache_state in STATES]
    return [(0, *key) for key in arms] + [(1, *key) for key in reversed(arms)]


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (797, 3, 0):
            raise ValueError("Expected the #797 cache-triples mailbox")
    (magic, version, rows, complete, flags, stride, demand, alias, scanout, spill, live, code,
     loop, middle, last, records, record_stride, line, launch, scan_hash) = HEADER.unpack_from(raw)
    if ((magic, version, rows, stride, records, record_stride) !=
            (0x44435431, 1, len(schedule()), ROW.size, RECORDS, STRIDE)):
        raise ValueError("Invalid DCT1 header")
    if complete > rows or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Invalid DCT1 packet length")
    result = dict(magic="DCT1", sha256=sha256(raw).hexdigest(), count=rows, complete=complete,
                  flags=flags, demand=demand, alias=alias, scanout=scanout, spill=spill, live=live,
                  code=code, loop=loop, middle=middle, last=last, records=records,
                  record_stride=record_stride, line=line, launch=launch, scan_hash=scan_hash, rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, visible, descending, state, bad = w[:5]
        before = dict(zip(REGISTERS, w[5:14], strict=True))
        after = dict(zip(REGISTERS, w[14:23], strict=True))
        v_start, dh, vh, mismatches, bad_tags, duration = w[23:29]
        c, samples = w[29:49], list(w[49:])
        row = dict(sequence=i + 1, visit=visit, video=VIDEO[visible], order=ORDERS[descending], cache=STATES[state],
                   flags=bad, before=before, after=after, v_start=v_start, demand_hash=dh, victim_hash=vh,
                   mismatches=mismatches, bad_tags=bad_tags, duration=duration,
                   previous_beam=c[0], anchor_beam=c[1], beam_edge=list(c[2:4]),
                   before_beam=dict(count=[c[4], c[6]], value=c[5]), opening=c[7], issue=c[8], ordered=c[9],
                   after_beam=dict(count=[c[10], c[12]], value=c[11]),
                   link_sum=c[13], mid_sum=c[14], end_sum=c[15], spill_sum=c[16], next=c[17], fcsr=c[18],
                   pre_tags=samples[:RECORDS * TOUCHES], post_tags=samples[RECORDS * TOUCHES:])
        if c[7] or c[8]:
            row["launch_age"] = [elapsed(c[7], c[3]), elapsed(c[7], c[2])]
            row["ordered_duration"] = elapsed(c[9], c[7])
            row["drain"] = elapsed(c[9], c[8])
        result["rows"].append(row)
    return result


def dirty(state, line):
    return state == "all-dirty" or (state == "one-dirty" and line == 1)


def digest(words):
    hash_ = 2166136261
    for value in words:
        hash_ = ((hash_ ^ value) * 16777619) & WORD_MASK
    return hash_


def sample_float(record, middle):
    return (0x3F800000 if middle else 0x40000000) + record * 0x8000


def demand_word(i, base):
    offset = (i * 4) % STRIDE
    if offset == 0 or offset == 16 or offset == 32:
        return base + i * 4
    if offset in (4, 20, 36):
        return sample_float(i * 4 // STRIDE, offset == 20)
    return (0x95E62B30 ^ (i * 0x01020305)) & WORD_MASK


@cache
def expected_digests(base, state):
    demand = digest(demand_word(i, base) for i in range(RECORDS * STRIDE // 4))
    victim = digest((0x73C40ADA ^ (i * 0x02040103) ^
                     (0xFFFF if i % 4 == 0 and (i * 4 % STRIDE) // LINE < TOUCHES
                      and dirty(state, (i * 4 % STRIDE) // LINE) else 0)) & WORD_MASK
                    for i in range(RECORDS * STRIDE // 4))
    return demand, victim


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        errs = [(r["sequence"], r["flags"], r["mismatches"], r["bad_tags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"DCT1 guest flags {packet['flags']:#x}, {packet['complete']}/{packet['count']}, {errs[:20]}")
    expected = (0x1BC1C0, 0x1BE1C0, 0x1CED80, 0x801ABA00, 0x80269000, 0x801AB600, 192, 256)
    if (tuple(packet[k] for k in ("demand", "alias", "scanout", "spill", "live", "code", "line", "launch")) != expected
            or not packet["code"] < packet["loop"] < packet["last"] < packet["code"] + 0x400
            or packet["loop"] & 31 or packet["middle"] - packet["loop"] != 5 * 4
            or packet["last"] - packet["middle"] != 8 * 4
            or packet["scan_hash"] != digest(0x52495249 if i // 1280 & 1 else 0x29492949 for i in range(38400))):
        raise ValueError("Unexpected DCT1 placement or schedule")
    base = packet["demand"] | 0x80000000
    mid = sum(sample_float(g, True) for g in range(RECORDS)) & WORD_MASK
    end = sum(sample_float(g, False) for g in range(RECORDS)) & WORD_MASK
    for row, key in zip(packet["rows"], schedule(), strict=True):
        if cohort_key(row) != key or row["flags"] or row["bad_tags"] or row["mismatches"]:
            raise ValueError(f"Unexpected DCT1 visit at {row['sequence']}")
        _, video, order, state = key
        first = base + (2 * LINE if order == "descending" else 0)
        links = sum(first + g * STRIDE for g in range(RECORDS)) & WORD_MASK
        if (tuple(row[k] for k in ("link_sum", "spill_sum", "mid_sum", "end_sum", "next", "fcsr")) !=
                (links, links, mid, end, first + RECORDS * STRIDE, 0)
                or (row["demand_hash"], row["victim_hash"]) != expected_digests(base, state)):
            raise ValueError(f"DCT1 input or result witness mismatch at {row['sequence']}")
        for i, (pre, post) in enumerate(zip(row["pre_tags"], row["post_tags"], strict=True)):
            g, l = divmod(i, TOUCHES)
            addr = packet["demand"] + g * STRIDE + l * LINE
            donor = addr + (0 if state == "resident" else 0x2000)
            if (pre & 0xFFFFFFC0 != ((donor >> 4) & 0xFFFFFF00) | 0xC0
                    or post & 0xFFFFFFC0 != ((addr >> 4) & 0xFFFFFF00) | 0xC0):
                raise ValueError(f"DCT1 tag witness mismatch at {row['sequence']}, line {i}")
        if (row["v_start"] != (0x002501FF if video == "visible" else 0x03FF0000) or
                row["previous_beam"] & 0x3FE != 190 or row["anchor_beam"] & 0x3FE != 192 or
                row["before_beam"]["value"] & 0x3FE != 192 or not 192 <= row["after_beam"]["value"] & 0x3FE <= 224 or
                not 256 <= row["launch_age"][0] <= 288 or not 0 < row["duration"] < 24000 or
                row["duration"] != elapsed(row["issue"], row["opening"]) or row["drain"] > 256):
            raise ValueError(f"DCT1 phase witness mismatch at {row['sequence']}")
        for s in (row["before"], row["after"]):
            if (s["status"] & 7 or s["mi_mask"] or s["cause"] & 0x400 or s["busy"] & ~8 or
                    s["ai_status"] & 0x80000000 or s["vi_control"] != 0x13016 or not s["ri"] & 0x20000):
                raise ValueError(f"DCT1 device witness mismatch at {row['sequence']}")


def compare(packet):
    if packet["complete"] != packet["count"]:
        return
    arms = {cohort_key(r): r for r in packet["rows"]}
    axes = (
        ("video", 1, (("visible", "empty"),)),
        ("order", 2, (("descending", "ascending"),)),
        ("cache", 3, (("clean", "resident"), ("one-dirty", "clean"),
                      ("all-dirty", "one-dirty"), ("all-dirty", "clean"))),
    )
    for axis, field, pairs in axes:
        for left, right in pairs:
            for key, row in arms.items():
                if key[field] != left:
                    continue
                peer = arms[key[:field] + (right,) + key[field + 1:]]
                yield contrast(((row, 1), (peer, -1)), kind=axis, left=left, right=right,
                               **{k: row[k] for k in ("visit", "video", "order", "cache") if k != axis})
    for visit in range(2):
        for video in VIDEO:
            for state in STATES[1:]:
                terms = [(arms[visit, video, order, cache_state], coeff)
                         for order, cache_state, coeff in (
                             ("descending", state, 1), ("ascending", state, -1),
                             ("descending", "resident", -1), ("ascending", "resident", 1))]
                yield contrast(terms, kind="order-cache", visit=visit, video=video, cache=state)
        for state in STATES:
            terms = [(arms[visit, video, order, state], coeff)
                     for video, order, coeff in (("visible", "descending", 1), ("visible", "ascending", -1),
                                                  ("empty", "descending", -1), ("empty", "ascending", 1))]
            yield contrast(terms, kind="order-video", visit=visit, cache=state)


def contrast(terms, **labels):
    rows = [r for r, _ in terms]
    phases = [r.get("launch_age") for r in rows]
    shared = [max(x[0] for x in phases), min(x[1] for x in phases)] if all(phases) else None
    if shared and shared[0] > shared[1]:
        shared = None
    return dict(labels, visits=[r["sequence"] for r in rows], shared=shared, phases=phases,
                same_ri_before=len({r["before"]["ri"] for r in rows}) == 1,
                flags=[r["flags"] for r in rows],
                signed={k: sum(r[k] * sign for r, sign in terms) for k in ("duration", "ordered_duration", "drain")}
                if shared and not any(r["flags"] for r in rows) else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        data["comparisons"] = list(compare(data))
        print(json.dumps(data, indent=2))
        if args.check:
            check(data)
    except (OSError, ValueError, IndexError, error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
