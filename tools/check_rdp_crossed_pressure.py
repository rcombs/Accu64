#!/usr/bin/env python3
"""Decode CRP2 and CRP3 and retain CPU work and phase-matched DP effects separately."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 1597, 0x43525032
PAIR_ID, PAIR_MAGIC = 2443, 0x43525033
HEADER_NAMES = """magic version count complete stride flags layout elapsed code load live sink
    command color depth texture scan slots cadence mid_age bytes""".split()
ROW_NAMES = """visit shape place clean flags command_hash color_hash depth_hash colored guards
    sp_before sp_after ri_before ri_after settled_start settled_end settled_current settled_status
    pending ack""".split()
SAMPLE_NAMES = """start end i0 i1 d0 d1 sink step dirty saved_i saved_d pre_i pre_d post_i post_d
    before0 before1 after0 after1 previous beam edge_lo edge_hi offer_lo offer_hi first_gate
    first_open first_close last_open last_close work data_or sum peak gate_peak late""".split()
MID_NAMES = "current_lo current current_hi mi_lo mi mi_hi beam status".split()
EDGE_NAMES = "last_negative first_positive_lo first_positive_hi".split()
HEADER = struct.Struct(">47I")
ROW = struct.Struct(">90I")
PAIRS = ((0x422800, 0x424800), (0x622800, 0x624800),
         (0x422800, 0x624800), (0x622800, 0x424800))
COMPACT_ARMS = (0, 1, 5, 2, 3, 7)


def delta(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def shared(*intervals):
    lo = max(i[0] for i in intervals)
    hi = min(i[1] for i in intervals)
    return [lo, hi] if lo <= hi else None


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated crossed-pressure header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_NAMES, words[:21], strict=True))
    if (p["magic"], p["version"]) not in ((MAGIC, 1), (MAGIC, 2), (PAIR_MAGIC, 1)) or p["stride"] != ROW.size:
        raise ValueError("incorrect crossed-pressure packet identity")
    paired = p["magic"] == PAIR_MAGIC
    if mailbox is not None and (mailbox["id"], mailbox["raw_magic"], mailbox["status"]) != (
            (PAIR_ID, "CRP3", 0) if paired else (ID, "CRP2", 0)):
        raise ValueError("crossed-pressure mailbox does not match its packet")
    valid_counts = (3, 24) if paired else (3, 6, 32)
    if (p["count"] not in valid_counts or p["complete"] > p["count"] or
            len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("incorrect crossed-pressure packet length")
    p["vi"] = list(words[21:35])
    p["banks"] = [dict(zip(("address", "before", "after"), words[i:i + 3], strict=True))
                  for i in range(35, 47, 3)]
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_NAMES, words[:20], strict=True))
        if paired:
            visit, arm = divmod(index, min(p["count"], 12))
            arm = 11 - arm if visit else arm
            r["mode"] = r.pop("clean")
            actual = r["visit"], r["shape"], r["place"], r["mode"]
            expected = visit, 1, arm // 3, arm % 3
        else:
            visit, arm = divmod(index, min(p["count"], 16))
            if p["count"] < 32:
                arm = COMPACT_ARMS[arm] + 8
            elif visit:
                arm = 15 - arm
            actual = r["visit"], r["shape"], r["place"], r["clean"]
            expected = visit, int(arm >= 8), (arm % 8) // 2, arm % 2
        if actual != expected:
            raise ValueError(f"incorrect crossed-pressure schedule at row {index}")
        r["sample"] = s = dict(zip(SAMPLE_NAMES, words[20:56], strict=True))
        s.update(zip(("last_i", "last_d", "start_gate", "late_first", "late_last", "programmed"),
                     words[67:73], strict=True))
        if paired:
            r["cached_last"] = s["before0"]
            r["backing"] = list(words[56:60])
        if p["version"] == 2:
            r["refresh_rearm"] = dict(zip(("rise", "vi_enable", "next_edge"), words[73:76], strict=True))
        r["mid"] = m = dict(zip(MID_NAMES, words[76:84], strict=True))
        r["terminal"] = dict(zip(EDGE_NAMES, words[84:87], strict=True))
        r["irq"] = dict(zip(EDGE_NAMES, words[87:90], strict=True))
        r["sequence"] = index
        if s["offer_hi"] and r["terminal"]["first_positive_hi"] and r["irq"]["first_positive_hi"]:
            r["launch"] = [delta(s["offer_lo"], s["edge_hi"]), delta(s["offer_hi"], s["edge_lo"])]
            r["opening"] = [delta(s["first_open"], s["edge_hi"]), delta(s["first_open"], s["edge_lo"])]
            r["cpu_span"] = delta(s["last_close"], s["first_open"])
            r["mid_age"] = [delta(m["current_lo"], s["offer_hi"]), delta(m["current_hi"], s["offer_lo"])]
            for cut in ("terminal", "irq"):
                event = r[cut]
                r[cut + "_age"] = [max(0, delta(event["last_negative"], s["offer_hi"])),
                                    delta(event["first_positive_hi"], s["offer_lo"])]
        rows.append(r)
    p["rows"] = rows
    return p


def compare(packet):
    if packet["magic"] == PAIR_MAGIC:
        yield from compare_pairs(packet)
        return
    rows = {(r["visit"], r["shape"], r["place"], r["clean"]): r
            for r in packet["rows"] if not r["flags"] and "launch" in r}
    pairs = {}
    for (visit, shape, place, clean), r in rows.items():
        resident_place = place % 2 if packet["count"] < 32 else place
        if not clean or (visit, shape, resident_place, 0) not in rows:
            continue
        q = rows[visit, shape, resident_place, 0]
        pairs[visit, shape, place] = pair = dict(
            visit=visit, shape=shape, place=place, sequences=[r["sequence"], q["sequence"]],
            launch=shared(r["launch"], q["launch"]), opening=shared(r["opening"], q["opening"]),
            mid_age=shared(r["mid_age"], q["mid_age"]), same_mid_beam=r["mid"]["beam"] == q["mid"]["beam"],
            same_ri=[r["ri_before"] == q["ri_before"], r["ri_after"] == q["ri_after"]],
            operations=r["sample"]["work"], late=[r["sample"]["late"], q["sample"]["late"]],
            skipped=[0, 0], cpu_span=r["cpu_span"] - q["cpu_span"],
            cpu_access_sum=r["sample"]["sum"] - q["sample"]["sum"],
            midpoint=r["mid"]["current"] - q["mid"]["current"],
            terminal=difference(r["terminal_age"], q["terminal_age"]),
            irq=difference(r["irq_age"], q["irq_age"]))
        yield dict(kind="clean_minus_resident", **pair)
    for (visit, shape, place), crossed in pairs.items():
        if place < 2 or (visit, shape, place - 2) not in pairs:
            continue
        single = pairs[visit, shape, place - 2]
        a, b, c, d = (packet["rows"][i] for i in crossed["sequences"] + single["sequences"])
        yield dict(kind="crossed_minus_single", visit=visit, shape=shape, place=place,
                   sequences=[r["sequence"] for r in (a, b, c, d)],
                   launch=shared(*(r["launch"] for r in (a, b, c, d))),
                   opening=shared(*(r["opening"] for r in (a, b, c, d))),
                   mid_age=shared(*(r["mid_age"] for r in (a, b, c, d))),
                   same_mid_beam=len({r["mid"]["beam"] for r in (a, b, c, d)}) == 1,
                   ri=[(r["ri_before"], r["ri_after"]) for r in (a, b, c, d)],
                   cpu_span=crossed["cpu_span"] - single["cpu_span"],
                   cpu_access_sum=crossed["cpu_access_sum"] - single["cpu_access_sum"],
                   midpoint=crossed["midpoint"] - single["midpoint"],
                   terminal=difference(crossed["terminal"], single["terminal"]),
                   irq=difference(crossed["irq"], single["irq"]))


def compare_pairs(packet):
    rows = {(r["visit"], r["place"], r["mode"]): r
            for r in packet["rows"] if not r["flags"] and "launch" in r}
    dirty_deltas = {}

    def aperture(*arms):
        return dict(sequences=[r["sequence"] for r in arms],
                    launch=shared(*(r["launch"] for r in arms)),
                    opening=shared(*(r["opening"] for r in arms)),
                    mid_age=shared(*(r["mid_age"] for r in arms)),
                    same_mid_beam=len({r["mid"]["beam"] & 0x3fe for r in arms}) == 1,
                    ri=[(r["ri_before"], r["ri_after"]) for r in arms])

    for (visit, place, mode), r in rows.items():
        if not mode:
            continue
        for control in range(mode):
            q = rows.get((visit, place, control))
            if q is None:
                continue
            fields = ("resident", "clean", "dirty")
            record = dict(kind=f"{fields[mode]}_minus_{fields[control]}", visit=visit, place=place,
                          **aperture(r, q),
                          work=[r["sample"]["work"], q["sample"]["work"]],
                          late=[r["sample"]["late"], q["sample"]["late"]],
                          cpu_span=r["cpu_span"] - q["cpu_span"],
                          cpu_access_sum=r["sample"]["sum"] - q["sample"]["sum"],
                          midpoint=r["mid"]["current"] - q["mid"]["current"],
                          terminal=difference(r["terminal_age"], q["terminal_age"]),
                          irq=difference(r["irq_age"], q["irq_age"]))
            if mode == 2:
                dirty_deltas[visit, place, control] = record
            yield record
    for (visit, place, control), crossed in dirty_deltas.items():
        single = dirty_deltas.get((visit, place - 2, control))
        if single is None:
            continue
        arms = [packet["rows"][i] for i in crossed["sequences"] + single["sequences"]]
        measure = "dirty_increment" if control else "dirty_total"
        yield dict(kind=f"crossed_minus_single_{measure}", visit=visit, place=place,
                   **aperture(*arms), cpu_access_sum=crossed["cpu_access_sum"] - single["cpu_access_sum"],
                   terminal=difference(crossed["terminal"], single["terminal"]),
                   irq=difference(crossed["irq"], single["irq"]))


def check(p):
    if p["flags"] or p["complete"] != p["count"]:
        failures = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"guest flags {p['flags']:#x}, {p['complete']}/{p['count']} complete, rows {failures}")
    for r in p["rows"]:
        s = r["sample"]
        first, last = PAIRS[r["place"]]
        if not r.get("mode", r.get("clean")):
            last = first
        if (s["d0"] & 0xffffff, s["d1"] & 0xffffff, s["work"], s["step"]) != (first, last, p["slots"], p["cadence"]):
            raise ValueError(f"wrong addresses or work at row {r['sequence']}")
        if p["magic"] == PAIR_MAGIC:
            dirty = r["mode"] == 2
            marker = p["slots"] if dirty else 0x31415926
            backing = [p["slots"] - 1 if dirty and address == first else
                       p["slots"] - 2 if dirty and address == last else 0x31415926
                       for address in (0x422800, 0x424800, 0x622800, 0x624800)]
            if s["late"] or r["cached_last"] != marker or r["backing"] != backing:
                raise ValueError(f"wrong cadence or dirty publication at row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["contrasts"] = list(compare(p))
        if not args.rows:
            del p["rows"]
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
