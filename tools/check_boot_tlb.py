#!/usr/bin/env python3
"""Decode the BTL1 Stage 1 probe and full indexed TLB survey."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


ENTRY_COUNT = 32
TAG_MASK = 0xC00000FFFFFFE000
HEADER = struct.Struct(">23I")
ENTRY = struct.Struct(">5I")
TIMING_HEADER = struct.Struct(">10I")
TIMING_ROWS = {1: struct.Struct(">14I"), 2: struct.Struct(">16I"), 3: struct.Struct(">21I"),
               4: struct.Struct(">22I")}


def entry(words):
    upper, lower, lo0, lo1, mask = words
    hi = upper << 32 | lower
    return dict(entryhi=hi, vpn2=(hi & TAG_MASK) >> 13, asid=hi & 0xFF,
                pagemask=mask, entrylo0=lo0, entrylo1=lo1,
                global_=bool(lo0 & lo1 & 1), valid=[bool(lo0 & 2), bool(lo1 & 2)])


def probe(index, entries, asid):
    matches = [slot for slot, e in enumerate(entries) if
               not (e["entryhi"] & TAG_MASK & ~e["pagemask"]) and (e["global_"] or e["asid"] == asid)]
    return dict(asid=asid, raw_index=index, miss=bool(index >> 31),
                slot=None if index >> 31 else index & 31, low_index_bits=index & 63,
                match_count=len(matches), matching_slots=matches)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] != 0 or (mailbox["id"], mailbox["raw_magic"]) not in ((173, "BTL1"), (1710, "TPC1")):
            raise ValueError("Expected the #173 BTL1 or #1710 TPC1 mailbox")
    if raw[:4] == b"TPC1":
        return decode_timing(raw) | dict(mailbox=mailbox)
    if len(raw) != HEADER.size + ENTRY_COUNT * ENTRY.size:
        raise ValueError("Unexpected BTL1 packet size")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x42544C31, 1, ENTRY_COUNT):
        raise ValueError("Missing or incomplete Stage 1 TLB survey")
    entries = [entry(words) for words in ENTRY.iter_unpack(raw[HEADER.size:])]
    initial = entry(h[9:14]) | dict(index=h[14])
    restored = entry(h[15:20]) | dict(index=h[20])
    return dict(
        scope="BTL1", mailbox=mailbox, initial_ri_select=h[3], boot_flags=h[4], count_begin=h[5],
        count_end=h[6], status=h[7], wired=h[8], initial=initial, restored=restored,
        cp0_restored=initial == restored,
        original_asid=probe(h[21], entries, initial["asid"]),
        zero_asid=probe(h[22], entries, 0), entries=entries,
    )


def elapsed(close, opening):
    return (close - opening) & 0xFFFFFFFF


def decode_timing(raw):
    if len(raw) < TIMING_HEADER.size:
        raise ValueError("Short TPC1 packet")
    h = TIMING_HEADER.unpack_from(raw)
    version = h[1]
    phase_sweep = version == 4
    cells = 48 if phase_sweep else 8
    total = 96 if phase_sweep else 32
    header_bytes = TIMING_HEADER.size + (4 if phase_sweep else 0)
    row = TIMING_ROWS.get(version)
    if h[0] != 0x54504331 or row is None or h[3] > total:
        raise ValueError("Unexpected TPC1 header")
    if len(raw) != header_bytes + total * row.size:
        raise ValueError("Unexpected TPC1 packet size")
    origin = struct.unpack_from(">I", raw, TIMING_HEADER.size)[0] if phase_sweep else None
    fall_tag = ((h[5] & 0x1FFFF000) >> 4) | 0x80
    rows = []
    for i in range(h[3]):
        w = row.unpack_from(raw, header_bytes + i * row.size)
        visit, hit, warm, ri_before, ri_after = w[:5]
        sample_at = {1: 5, 2: 7, 3: 7, 4: 8}[version]
        opening, branch, fall, jump, close, index, lo0, lo1, tag = w[sample_at:sample_at + 9]
        edge = w[5:min(sample_at, 7)]
        age = [elapsed(opening, bound) for bound in reversed(edge)] if any(edge) else None
        cell = i % cells if visit % 2 == 0 else cells - 1 - i % cells
        arm = cell % 8
        if (visit, hit, warm) != (i // cells, arm & 1, arm >> 1):
            raise ValueError(f"Unexpected TPC1 visit at row {i}")
        rows.append(dict(visit=visit, hit=bool(hit), warm=warm, ri_before=ri_before, ri_after=ri_after,
                         open=opening, branch=branch, fall=fall, jump=jump, close=close,
                         ri_edge=edge, age=age,
                         index=index, lo0=lo0, lo1=lo1, fall_tag=tag, fall_resident=tag & 0xFFFFFFC0 == fall_tag,
                         probe_count=elapsed(branch, opening), return_count=elapsed(close, branch),
                         full_count=elapsed(close, opening), fall_count=elapsed(fall, branch) if hit else None,
                         final_jump_count=elapsed(close, jump) if hit else None))
        if version >= 3:
            first, second, before_branch, after_close, last = w[sample_at + 9:]
            stamps = (first, second, opening, close, after_close, last)
            gap = elapsed(branch, before_branch)
            opening_half, closing_half = elapsed(second, first), elapsed(after_close, close)
            if (opening_half not in (1, 2) or elapsed(opening, first) != 4 or gap not in (1, 2) or
                    closing_half not in (0, 1) or elapsed(last, close) != 1):
                raise ValueError(f"Invalid TPC1 timestamp spacing at row {i}")
            clocks = 2 * elapsed(close, opening) + 1 + closing_half - opening_half
            probe_clocks = 2 * elapsed(branch, opening) + 3 - gap - opening_half
            rows[-1].update(stamps=stamps, branch_before=before_branch, probe_clocks=probe_clocks,
                            full_clocks=clocks, return_clocks=clocks - probe_clocks)
        if phase_sweep:
            if w[7] != cell // 8:
                raise ValueError(f"Unexpected TPC1 requested phase at row {i}")
            rows[-1].update(phase=w[7], opening_phase=2 * (elapsed(opening, origin) % 3) + opening_half - 1)
    contrasts = []
    for r in rows:
        for other in rows:
            if (r["visit"] != other["visit"] or r["hit"] != other["hit"]
                    or r.get("phase") != other.get("phase")):
                continue
            if r["warm"] in (0, 1) and other["warm"] == r["warm"] + 2:
                axis = "cold return minus warm return"
            elif r["warm"] in (0, 2) and other["warm"] == r["warm"] + 1:
                axis = "cold fall-through minus warm fall-through"
            else:
                continue
            contrast = dict(visit=r["visit"], hit=r["hit"], axis=axis,
                            cold_residency=r["warm"], warm_residency=other["warm"],
                            return_delta=r["return_count"] - other["return_count"],
                            full_delta=r["full_count"] - other["full_count"])
            if version >= 3:
                contrast.update(return_clocks_delta=r["return_clocks"] - other["return_clocks"],
                                full_clocks_delta=r["full_clocks"] - other["full_clocks"])
            if phase_sweep:
                contrast["phase"] = r["phase"]
            contrasts.append(contrast)
    data = dict(scope="TPC1", version=version, ready=bool(h[2]), complete=h[3], code=h[4], fall_pc=h[5],
                return_pc=h[6], vi_control=h[7], h_start=h[8], elapsed_count=h[9], rows=rows, contrasts=contrasts)
    if phase_sweep:
        data["phase_origin"] = origin
    return data


def print_timing(data):
    total = 96 if data["version"] == 4 else 32
    print(f"  {data['complete']}/{total} samples, ready={data['ready']}")
    unit = "clocks" if data["version"] >= 3 else "count"
    probe, returned = f"probe_{unit}", f"return_{unit}"
    for hit in (False, True):
        for warm in range(4):
            rows = [r for r in data["rows"] if r["hit"] == hit and r["warm"] == warm]
            if rows:
                print(f"  {'hit ' if hit else 'miss'} cache={warm:x}  "
                      f"probe {min(r[probe] for r in rows)}..{max(r[probe] for r in rows)} {unit}, "
                      f"return {min(r[returned] for r in rows)}..{max(r[returned] for r in rows)} {unit}, "
                      f"fall-through resident {sum(r['fall_resident'] for r in rows)}/{len(rows)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        data = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(path=str(path), **data)))
            continue
        print(path)
        if data["scope"] == "TPC1":
            print_timing(data)
            continue
        for label in ("original_asid", "zero_asid"):
            p = data[label]
            print(f"  {label}={p['asid']:#04x}, Index={p['raw_index']:#010x}, "
                  f"miss={int(p['miss'])}, {p['match_count']} matching surveyed slots")
        entries = data["entries"]
        tags = Counter((e["vpn2"], e["asid"], e["pagemask"], e["global_"]) for e in entries)
        print(f"  {len(tags)} distinct tags, {sum(sum(e['valid']) for e in entries)} valid halves, "
              f"staging registers restored={data['cp0_restored']}")


if __name__ == "__main__":
    main()
