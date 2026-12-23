"""Decode DPA1/DPP1/DPG1 and compare posted-store admission and the following allocation."""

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
PAGE_HEADER = struct.Struct(">34I")
PAGE_ROW = struct.Struct(">51I")
GAP_ROW = struct.Struct(">55I")
GAP_CASES = [(gap, 0) for gap in (0, 4, 12, 16, 18, 20, 24, 40, 64)] + [
    (gap, 64) for gap in (0, 18, 64)
]
FORMS = [(words, 0) for words in range(8)] + list(product((3, 4, 5), (1, 2)))
PAGE_FORMS = (0, 1, 3, 5)
TIMES = ("predecessor", "admission", "successor")
AXES = ("visit", "words", "lead", "dirty", "phase")
PAGE_AXES = (*AXES, "placement", "sink_index")
GAP_AXES = (*AXES, "gap", "settle")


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
    page = raw[:4] == b"DPP1"
    gap = raw[:4] == b"DPG1"
    if page:
        magic, case_id, axes, header, row = "DPP1", 2472, PAGE_AXES, PAGE_HEADER, PAGE_ROW
    elif gap:
        magic, case_id, axes, header, row = "DPG1", 2464, GAP_AXES, HEADER, GAP_ROW
    else:
        magic, case_id, axes, header, row = "DPA1", 2464, AXES, HEADER, ROW
    if len(raw) < header.size:
        raise ValueError(f"Truncated {magic} header")
    h = header.unpack_from(raw)
    _, version, stride, expected, complete, flags, full, elapsed = h[:8]
    if raw[:4] != magic.encode() or (version, stride) != (1, row.size) or (not gap and full not in (0, 1)):
        raise ValueError(f"Unknown {magic} packet layout")
    if mailbox is not None:
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (case_id, 0, magic):
            raise ValueError(f"Expected the #{case_id} {magic} mailbox")
        if mailbox["parameter"] not in ((1,) if gap else (0, 1)):
            raise ValueError(f"{magic} mailbox profile mismatch")
    phases = range(6) if gap or full else (0, 3)
    if page:
        cells = [(words, 0, dirty, clock, place, sink) for words, place, sink, dirty, clock in
                 product(PAGE_FORMS, range(3), range(2), range(2), phases)]
    elif gap:
        cells = [(words, 0, 1, clock, gap, settle) for (gap, settle), words, clock in
                 product(GAP_CASES, (0, 3), phases)]
    else:
        cells = [(words, lead, dirty, clock) for (words, lead), dirty, clock in product(FORMS, range(2), phases)]
    order = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(order) or complete > expected or len(raw) != header.size + complete * row.size:
        raise ValueError(f"Invalid {magic} packet length")

    rows = []
    for i, w in enumerate(row.iter_unpack(raw[header.size:])):
        key = w[:5] + w[48:50]
        if key != order[i]:
            raise ValueError(f"Unexpected {magic} visit at row {i}")
        ri, stamps = w[10:16], w[22:32]
        spans, measured_phases = clocks(stamps)
        if not w[5]:
            opening_phase = phase(stamps)
            if gap and spans is not None:
                first, second = w[50:52]
                offer_half = relative(second, first)
                close_half = relative(stamps[6], stamps[5])
                runway = interval(stamps[5], first, close_half, offer_half)
                if offer_half not in (0, 1) or runway != w[48] + 4:
                    raise ValueError(f"Incorrect {magic} gap at row {i}")
                opening_phase = cpu_phase(relative(stamps[2], full), relative(stamps[1], stamps[0]) - 1)
                spans = (spans[0], spans[1] - w[49], interval(second, stamps[7], 1 - offer_half,
                                                              relative(stamps[8], stamps[7])))
                measured_phases = tuple((value - 2 * (full % 3) + 2 * (stamp < full)) % 6 for value, stamp in
                                        zip(measured_phases, (stamps[2], stamps[4], stamps[5], stamps[6], stamps[7])))
            if spans != w[34:37] or opening_phase != key[4] or (page and sum(spans) != w[50]):
                raise ValueError(f"Incorrect {magic} reconstruction at row {i}")
        age = (relative(stamps[2], ri[1]), relative(stamps[2], ri[0])) if any(ri[:2]) else None
        rows.append(dict(zip(axes, key)) | dict(flags=w[5], mi=w[6:8], work_request=w[8:10],
            ri=ri, beam=w[16:18], tags=w[18:22], stamps=stamps, saved_tags=w[32:34],
            phases=measured_phases, age=age, **dict(zip(TIMES, w[34:37])),
            victim=w[37:39], target=w[39:41], sink=w[41:48]))
        if page:
            rows[-1]["total"] = w[50]
        if gap:
            rows[-1].update(offer=w[50:52], prime=w[52:55])
    layout = dict(zip(("code", "predecessor_pc", "posted_pc", "successor_pc", "target", "victim"), h[8:14]))
    if page:
        return layout | dict(magic=magic, mailbox=mailbox, complete=complete, expected=expected, flags=flags,
            full=bool(full), elapsed_count=elapsed, age=h[14], next=h[15:18], sinks=h[18:20], video=h[20:], rows=rows)
    addresses = ("code", "predecessor_pc", "posted_pc", "successor_pc", "target", "victim", "sink", "age")
    if gap:
        return dict(zip(addresses, h[8:16])) | dict(magic=magic, mailbox=mailbox, complete=complete, expected=expected,
            flags=flags, origin=full, elapsed_count=elapsed, video=h[16:30], rows=rows)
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
    magic = a["magic"]
    if magic != b["magic"]:
        raise ValueError("Comparison needs two packets of the same scope")
    axes, times = (PAGE_AXES, (*TIMES, "total")) if magic == "DPP1" else (GAP_AXES if magic == "DPG1" else AXES, TIMES)
    keyed = {tuple(r[k] for k in axes): r for r in a["rows"]}
    pairs = []
    for r in b["rows"]:
        key = tuple(r[k] for k in axes)
        old = keyed.get(key)
        if old is not None and (age := opening(old, r)) is not None:
            pairs.append(dict(zip(axes, key)) | dict(age=age, **{k: r[k] - old[k] for k in times}))
    return pairs


def page_pairs(packet):
    rows = {tuple(r[k] for k in PAGE_AXES): r for r in packet["rows"]}
    result = {name: [] for name in ("other page minus same page", "stores minus NOP",
                                   "sink interaction", "dirty interaction")}
    measures = (*TIMES, "total")

    def append(name, row, base, positive=None, negative=None):
        group = (row, base) if positive is None else (row, base, positive, negative)
        age = opening(*group) if all(group) else None
        if age is not None:
            signed = {k: row[k] - base[k] for k in measures}
            if positive is not None:
                signed = {k: v - (positive[k] - negative[k]) for k, v in signed.items()}
            result[name].append({k: row[k] for k in PAGE_AXES} | dict(age=age, **signed))

    for key, row in rows.items():
        visit, words, lead, dirty, clock, place, sink = key
        base = rows.get((visit, 0, lead, dirty, clock, place, sink))
        if place:
            append("other page minus same page", row, rows.get((*key[:5], 0, sink)))
        if words:
            append("stores minus NOP", row, base)
        if words and sink:
            append("sink interaction", row, base, rows.get((*key[:6], 0)),
                   rows.get((visit, 0, lead, dirty, clock, place, 0)))
        if words and dirty:
            append("dirty interaction", row, base, rows.get((visit, words, lead, 0, clock, place, sink)),
                   rows.get((visit, 0, lead, 0, clock, place, sink)))
    return result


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


def gap_pairs(packet):
    rows = {(r["visit"], r["phase"], r["gap"], r["settle"], r["words"]): r for r in packet["rows"]}
    pairs = []
    for (visit, clock, gap, settle, words), row in rows.items():
        base = rows.get((visit, clock, gap, settle, 0))
        if words and base and (age := opening(row, base)) is not None:
            pairs.append(dict(visit=visit, phase=clock, gap=gap, settle=settle, age=age,
                              **{k: row[k] - base[k] for k in TIMES}))
    return {"stores minus NOP": pairs}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    for path in args.packet:
        data = decode(path.read_bytes())
        page, gap = data["magic"] == "DPP1", data["magic"] == "DPG1"
        signs = page_pairs(data) if page else gap_pairs(data) if gap else paired(data)
        pairs = compare(reference, data) if reference is not None else []
        if reference is None:
            reference = data
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=signs, minus_first=pairs)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}")
        if gap:
            print("settle  gap   NOP alloc  post alloc  Δ admission  Δ successor  (CPU clocks)")
            for spacing, settle in GAP_CASES:
                rows = [r for r in data["rows"] if (r["gap"], r["settle"]) == (spacing, settle) and not r["flags"]]
                matched = [r for r in signs["stores minus NOP"] if (r["gap"], r["settle"]) == (spacing, settle)]
                columns = ([r["successor"] for r in rows if r["words"] == words] for words in (0, 3))
                values = [*columns, [r["admission"] for r in matched], [r["successor"] for r in matched]]
                print(f"{settle:6} {spacing:4}" + "".join(f"{span(value):>12}" for value in values))
            print(f"{len(signs['stores minus NOP'])} posted/NOP matches, {len(pairs)} matched openings vs first packet")
            continue
        if page:
            print("successor   sink        words dirty predecessor   admission  successor      total  (CPU clocks)")
            for place, sink, words, dirty in product(range(3), range(2), PAGE_FORMS, range(2)):
                rows = [r for r in data["rows"] if
                        (r["placement"], r["sink_index"], r["words"], r["dirty"]) == (place, sink, words, dirty)]
                values = "".join(f"{span([r[k] for r in rows]):>11}" for k in (*TIMES, "total"))
                print(f"{data['next'][place]:#010x}  {data['sinks'][sink]:#010x}  {words:5} {dirty:5} {values}")
            print(f"{len(pairs)} matched openings vs first packet")
            continue
        print("words lead  victim  predecessor   admission  successor  (CPU clocks)")
        for (words, lead), dirty in product(FORMS, range(2)):
            rows = [r for r in data["rows"] if (r["words"], r["lead"], r["dirty"]) == (words, lead, dirty)]
            if rows:
                numbers = "".join(f"{span([r[k] for r in rows]):>11}" for k in TIMES)
                print(f"{words:5} {lead:4}  {'dirty' if dirty else 'clean':6} {numbers}")
        print(f"{len(pairs)} matched openings vs first packet")


if __name__ == "__main__":
    main()
