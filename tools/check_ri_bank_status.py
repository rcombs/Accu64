#!/usr/bin/env python3
"""Decode read-only RI bank status, RAM controls and Count brackets."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as mailbox

HEADER = struct.Struct(">4s29I")
EDGE_HEADER = struct.Struct(">4I")
ROW = struct.Struct(">37I")
EDGE_ROW = struct.Struct(">28I")
PROGRESSIVE_HEADER = struct.Struct(">4s12I")
PROGRESSIVE_ROWS = {164: struct.Struct(">41I"), 168: struct.Struct(">42I")}
OPS = ("sham", "load", "store")
ANCHORS = (0x0d7000, 0x1d7000)
TARGETS = (0, 0x800, 0x100000, 0x100800)
CELLS = len(ANCHORS) * len(TARGETS) * len(OPS) * 2
EDGE_CELLS = len(ANCHORS) * 2 * 2 * 3
KEYS = (
    "version", "stride", "count", "complete", "flags", "elapsed", "code", "start",
    "access", "status", "last", "port", "memory", "type", "device", "select", "maker",
    "mi_before", "mi_after", "h_sync", "leap", "vi_before", "vi_after", "h_start",
    "v_start", "ri_before", "ri_after", "busy_before", "busy_after",
)


def read(words):
    return dict(zip(("lo", "word", "hi"), words, strict=True))


def edge_stamp(words):
    return dict(zip(("lo", "hi", "ri"), words, strict=True))


def decode_progressive(data, parameter):
    if len(data) < PROGRESSIVE_HEADER.size:
        raise ValueError("Truncated RBP1 header")
    magic, stride, count, expected, flags, origin, control, h_sync, v_sync, leap, horizontal, *windows = (
        PROGRESSIVE_HEADER.unpack_from(data)
    )
    if (magic != b"RBP1" or stride not in PROGRESSIVE_ROWS or expected not in (16, 64, 80) or count > expected
            or (parameter == 0 and expected != 16) or (parameter == 1 and expected not in (64, 80))
            or len(data) != PROGRESSIVE_HEADER.size + count * stride):
        raise ValueError("Unsupported RBP1 layout")

    rows = []
    for index, words in enumerate(PROGRESSIVE_ROWS[stride].iter_unpack(data[PROGRESSIVE_HEADER.size:])):
        passing, address, bank, cuts, stored, cost, complete, row_flags = words[:8]
        mode, index_in_mode = divmod(index, expected // 2)
        if index_in_mode >= 32:
            probe, total, position = 2, 8, index_in_mode - 32
        elif index_in_mode >= 8:
            probe, total, position = 1, 24, index_in_mode - 8
        else:
            probe, total, position = 0, 8, index_in_mode
        position = total - 1 - position if mode else position
        cell = position // 2 if probe == 1 else position
        if ((passing, address, bank, cuts, stored, cost) != (
                mode, ANCHORS[cell & 1], (cell // 2) & 1,
                position // 8 if probe == 1 else position // 4 + 1, position & 1 if probe == 1 else 1, probe)
                or complete not in (0, 1)):
            raise ValueError(f"Unexpected RBP1 visit {index}")
        sample = words[8:-2]
        rows.append(dict(
            passing=passing, address=address, start_bank=bank, cuts=cuts, stored=stored,
            cost=cost, complete=complete, flags=row_flags, start=read(sample[:3]),
            open_beam=read(sample[3:6]), prime=sample[6], clean=read(sample[7:10]),
            offer=sample[10:12], dirty=read(sample[12:15]),
            edges=[read(sample[15+3*i:18+3*i]) for i in range(cuts)], after=read(sample[21:24]),
            close_beam=read(sample[24:27]), successor=read(sample[27:30]), end_ri=sample[30],
            poll_gap=sample[31] if len(sample) == 32 else None, backing=words[-2], guard=words[-1],
        ))
    return dict(expected=expected, complete=count, flags=flags, origin=origin, control=control,
                h_sync=h_sync, v_sync=v_sync, leap=leap, horizontal=horizontal, windows=windows, rows=rows)


def decode(data):
    parameter = None
    if data[:4] == b"ASMB":
        info, data = mailbox(data)
        parameter = info["parameter"]
        if info["id"] != 1595 or parameter not in (0, 1) or info["status"]:
            raise ValueError("Expected the #1595 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RBS1 packet")
    magic, *values = HEADER.unpack_from(data)
    report = dict(zip(KEYS, values, strict=True))
    if (magic != b"RBS1" or report["version"] not in (1, 2, 3) or
            (report["stride"], report["count"]) != (ROW.size, 2 * CELLS)):
        raise ValueError("Unsupported RBS1 layout")
    offset = HEADER.size
    count = 0
    report["edges"] = []
    if report["version"] >= 2:
        if len(data) < offset + EDGE_HEADER.size:
            raise ValueError("Truncated RBS1 edge header")
        stride, count, pc, topology = EDGE_HEADER.unpack_from(data, offset)
        offset += EDGE_HEADER.size
        if stride != EDGE_ROW.size or count > 2 * EDGE_CELLS or topology not in (0, 1) or (count and not topology):
            raise ValueError("Unsupported RBS1 edge layout")
        report.update(edge_complete=count, edge_access=pc, topology=topology)
    row_end = offset + ROW.size * report["complete"]
    edge_end = row_end + EDGE_ROW.size * count
    if (report["complete"] > report["count"] or len(data) < edge_end
            or (report["version"] < 3 and len(data) != edge_end)):
        raise ValueError("Invalid RBS1 packet length")
    report["rows"] = []
    for index, words in enumerate(ROW.iter_unpack(data[offset:row_end])):
        visit, anchor, target, op, pattern, flags, ri_before, ri_after, backing, guard = words[:10]
        order, ordinal = divmod(index, CELLS)
        position = CELLS - 1 - ordinal if order else ordinal
        pair, seed = divmod(position, 2)
        address, operation = divmod(pair, len(OPS))
        side, placement = divmod(address, len(TARGETS))
        if (visit, anchor, target, op, pattern) != (
            order, ANCHORS[side] + 8 * seed, (ANCHORS[side] ^ TARGETS[placement]) + 8 * seed,
            operation, seed,
        ):
            raise ValueError(f"Unexpected RBS1 visit {index}")
        report["rows"].append(dict(
            visit=visit, anchor=anchor, target=target, placement=placement, op=OPS[op], pattern=pattern,
            flags=flags, ri_before=ri_before, ri_after=ri_after, backing=backing, guard=guard,
            prime=read(words[10:13]), before=read(words[13:16]), operation=read(words[16:19]),
            drain=words[19], after=read(words[20:23]), reread=read(words[23:26]), final=read(words[26:29]),
            i_pre=words[29:33], i_post=words[33:37],
        ))
    for index, words in enumerate(EDGE_ROW.iter_unpack(data[row_end:edge_end])):
        visit, address, op, bank, cuts, observed, flags = words[:7]
        order, ordinal = divmod(index, EDGE_CELLS)
        position = EDGE_CELLS - 1 - ordinal if order else ordinal
        group, expected_cuts = divmod(position, 3)
        bank_group, operation = divmod(group, 2)
        anchor, start_bank = divmod(bank_group, 2)
        if ((visit, address, op, bank, cuts) != (order, ANCHORS[anchor], operation + 1, start_bank, expected_cuts)
                or observed not in (0, 1)):
            raise ValueError(f"Unexpected RBS1 edge visit {index}")
        row = dict(visit=visit, address=address, op=OPS[op], start_bank=bank, cuts=cuts,
                   observed=observed, flags=flags)
        if observed:
            row.update(start=edge_stamp(words[7:10]), operation=[words[10], words[11]],
                       before=dict(word=words[12], hi=words[13]),
                       edges=[edge_stamp(words[14 + 3*i:17 + 3*i]) for i in range(cuts)],
                       after=read(words[20:23]), reread=read(words[23:26]), end_ri=words[26], prime=words[27])
        report["edges"].append(row)
    if report["version"] == 3:
        report["progressive"] = decode_progressive(data[edge_end:], parameter)
    return report


def summarize(rows):
    by_arm = defaultdict(Counter)
    transitions = defaultdict(Counter)
    for r in rows:
        anchor = r["anchor"] & ~15
        arm = f"{anchor:06x}/{TARGETS[r['placement']]:06x}/{r['op']}"
        before, after, final = (r[k]["word"] for k in ("before", "after", "final"))
        by_arm[arm][(before, after, final)] += 1
        transitions[r["op"]][(before ^ after, after ^ final)] += 1
    return dict(
        words={k: {"%08x/%08x/%08x" % values: count for values, count in bank.items()}
               for k, bank in by_arm.items()},
        xor={k: {"%08x/%08x" % values: count for values, count in bits.items()}
             for k, bits in transitions.items()},
    )


def duration(bracket):
    return (bracket["hi"] - bracket["lo"]) % 2**32


def summarize_edges(rows):
    states = defaultdict(Counter)
    timings = defaultdict(list)
    pairs = defaultdict(dict)
    for row in rows:
        cohort = (row["visit"], row["address"], row["start_bank"], row["cuts"])
        label = f'{row["address"]:06x}/bank{row["start_bank"]}/{row["cuts"]}'
        if not row["observed"] or row["flags"]:
            states[label]["unresolved"] += 1
            continue
        bit = 0x100 << ((row["address"] >> 20) & 1)
        before, after = (bool(row[tap]["word"] & bit) for tap in ("before", "after"))
        states[label][f'{row["op"]}/{int(before)}->{int(after)}'] += 1
        reread = duration(row["reread"])
        timings[f'{label}/{row["op"]}'].append(reread)
        pairs[cohort][row["op"]] = reread
    signed = defaultdict(list)
    for (_, address, bank, cuts), pair in pairs.items():
        if len(pair) == 2:
            signed[f'{address:06x}/bank{bank}/{cuts}'].append(pair["store"] - pair["load"])
    return dict(states=states, reread_count=timings, store_minus_load_count=signed)


def summarize_progressive(rows):
    states = defaultdict(Counter)
    matches = defaultdict(dict)
    for row in rows:
        label = f"{row['passing']}/{row['address']:06x}/bank{row['start_bank']}/{row['cuts']}"
        arm = "same" if row["cost"] == 2 else "store" if row["stored"] else "sham"
        if not row["complete"] or row["flags"]:
            states[label][f"{arm}/invalid"] += 1
            continue
        bit = 0x100 << ((row["address"] >> 20) & 1)
        levels = (int(bool(row[phase]["word"] & bit)) for phase in ("clean", "dirty", "after"))
        states[label][arm + "/" + "->".join(map(str, levels))] += 1
        if row["cost"]:
            anchor = row["edges"][-1] if row["cuts"] else row["start"]
            read_open = row["successor"]["lo"]
            matches[label][arm] = ((read_open - anchor["hi"]) % 2**32, (read_open - anchor["lo"]) % 2**32,
                                   duration(row["successor"]))
    comparisons = {}
    page_comparisons = {}
    for label, pair in matches.items():
        if "store" in pair and "sham" in pair:
            store, sham = pair["store"], pair["sham"]
            comparisons[label] = dict(store_age=store[:2], sham_age=sham[:2], store_count=store[2], sham_count=sham[2],
                                      age_overlap=max(store[0], sham[0]) <= min(store[1], sham[1]),
                                      store_minus_sham=store[2] - sham[2])
        if "store" in pair and "same" in pair:
            different, same = pair["store"], pair["same"]
            page_comparisons[label] = dict(different_age=different[:2], same_age=same[:2],
                                           different_count=different[2], same_count=same[2],
                                           age_overlap=max(different[0], same[0]) <= min(different[1], same[1]),
                                           different_minus_same=different[2] - same[2])
    return dict(states=states, successor=comparisons, page=page_comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    rows = report.pop("rows")
    edges = report.pop("edges")
    report["row_flags"] = Counter(r["flags"] for r in rows)
    report["status_words"] = summarize(rows)
    if report["version"] >= 2:
        report["edge_observations"] = summarize_edges(edges)
    progressive = report.get("progressive")
    progressive_invalid = False
    if progressive:
        visits = progressive.pop("rows")
        progressive.update(summarize_progressive(visits))
        progressive_invalid = (progressive["complete"] != progressive["expected"] or progressive["flags"] != 0
                               or any(not visit["complete"] or visit["flags"] for visit in visits))
        if args.rows:
            progressive["rows"] = visits
    if args.rows:
        report["rows"] = rows
        report["edges"] = edges
    print(json.dumps(report, indent=2))
    incomplete = report["complete"] != report["count"] or (
        report.get("topology") and len(edges) != 2 * EDGE_CELLS
    )
    return args.check and (incomplete or report["flags"] != 0 or any(r["flags"] for r in rows) or progressive_invalid)


if __name__ == "__main__":
    raise SystemExit(main())
