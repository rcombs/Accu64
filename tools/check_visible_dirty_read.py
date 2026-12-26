#!/usr/bin/env python3
"""Decode the original-console visible dirty-read packet and retain per-coordinate contrasts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">29I")
DEVICES = struct.Struct(">28I")
DEVICE_FIELDS = ("sp", "dpc", "start", "end", "current", "clock", "cmd_busy", "pipe_busy",
                 "ai_len", "ai_status", "pi", "si", "mi")
ROW = struct.Struct(">41I")
FINE = struct.Struct(">61I")
BANK = 0x10000
ROUTES = ("prefix", "same-bank", "other-bank", "resident")
VERSIONS = (0x56445231, 0x56445232, 0x56445233, 0x56445234)
COMPACT_LEGACY_ROWS = 48
COMPACT_RELEASE_START = 64


def delta(end, start):
    return (end - start) & 0xffffffff


def phase(opening, origin):
    return (2 * (delta(opening[2], origin) % 3) + delta(opening[1], opening[0]) - 1) % 6


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VDR header")
    (magic, count, expected, flags, stride, argument, origin, scan, scan_hash, code,
     demand_pc, peer_pc, refresh, opening_phase, elapsed, *vi) = HEADER.unpack_from(raw)
    row_offset = HEADER.size + (DEVICES.size if magic in VERSIONS[1:] else 0)
    fine_offset = row_offset + count * stride
    release_packet = magic == VERSIONS[3]
    release_start = COMPACT_RELEASE_START if argument == 0 else 0
    fine_rows = max(0, count - release_start) if release_packet else 0
    if (magic not in VERSIONS or stride != ROW.size or count > expected or
            len(raw) != fine_offset + fine_rows * FINE.size):
        raise ValueError("Invalid VDR packet or row extent")
    devices = None
    if magic in VERSIONS[1:]:
        *markers, ai_before, ai_after = DEVICES.unpack_from(raw, HEADER.size)
        devices = dict(before=dict(zip(DEVICE_FIELDS, markers[:13], strict=True)),
                       after=dict(zip(DEVICE_FIELDS, markers[13:], strict=True)),
                       ai_control=[ai_before, ai_after])
    rows = []
    for index, values in enumerate(ROW.iter_unpack(raw[row_offset:fine_offset])):
        (visible, age, line, dirty, route, gap, desired_phase, bad,
         first_or_pair, peer_clocks, prefix_to_peer, victim_word,
         pre_tag, peer_pre_tag, edge_lo, edge_hi, beam, refresh_before, prime_open, prime_close,
         open_a, open_b, open_c, peer_a, peer_b, peer_c, close_a, close_b, close_c,
         word, peer_word, prime_word, post_tag, peer_post_tag, beam_after, refresh_after,
         clear_cause, rise_cause, *demand_tail) = values
        opening = (open_a, open_b, open_c)
        successor = (peer_a, peer_b, peer_c)
        release = release_packet and index >= release_start
        admission = magic in VERSIONS[2:] and (argument != 0 or index >= COMPACT_LEGACY_ROWS)
        realized_phase = phase(opening, origin) if not bad else None
        closing_phase = None
        if not bad:
            closing_phase = (2 * (delta(close_a, origin) % 3) + delta(close_b, close_a) - 1) % 6
        rows.append(dict(
            visible=bool(visible), age=age, line=line, dirty=bool(dirty), route=ROUTES[route],
            gap=gap, phase=desired_phase, opening_phase=realized_phase, closing_phase=closing_phase,
            demand_issue_phase=(realized_phase + 1) % 6 if realized_phase is not None else None,
            section="release" if release else "admission" if admission else "recovery",
            flags=bad, first_or_pair=first_or_pair,
            demand_response=first_or_pair - 2 if route == 0 else prefix_to_peer - gap,
            successor_response=peer_clocks, prefix_to_peer=prefix_to_peer,
            successor_offer_phase=(phase(successor, origin) + 1) % 6 if route and not bad else None,
            victim_word=victim_word, pre_tag=pre_tag, peer_pre_tag=peer_pre_tag, edge=(edge_lo, edge_hi),
            beam=beam, refresh_before=refresh_before, prime=(prime_open, prime_close),
            opening=opening, successor=successor, close=(close_a, close_b, close_c),
            demand_age=(delta(open_c, edge_hi), delta(open_c, edge_lo) + 1),
            successor_age=(delta(peer_c, edge_hi), delta(peer_c, edge_lo) + 1) if route else None,
            word=word, peer_word=peer_word, prime_word=prime_word,
            post_tag=post_tag, peer_post_tag=peer_post_tag, beam_after=beam_after,
            refresh_after=refresh_after, clear_cause=clear_cause, rise_cause=rise_cause,
            demand_tail=demand_tail,
        ))
        if release:
            witness = FINE.unpack_from(raw, fine_offset + (index - release_start) * FINE.size)
            prior, stamps = witness[:4], witness[4:10]
            first, target, half = witness[10:13]
            cause = witness[13:]
            reference_half = delta(stamps[1], stamps[0]) - 1
            issue_age = 2 * delta(open_c, edge_hi) + half - reference_half
            response = rows[-1]["demand_response"]
            response_phase = (realized_phase + response) % 6 if not bad else None
            rows[-1].update(
                fine=dict(prior=(prior[:2], prior[2:]), stamps=stamps, first_high=first,
                          target=(target, half), cause=cause),
                age_units="CPU clocks", demand_age=(issue_age, issue_age + 1) if not bad else None,
                response_age=(issue_age + response, issue_age + response + 1) if not bad else None,
                response_phase=response_phase,
            )
            if not bad:
                offer = issue_age + 1 + (-(realized_phase + 1)) % 3
                service = issue_age + response - response_phase % 3
                rows[-1]["possible_offer_slot"] = (offer, offer + 1)
                rows[-1]["possible_service_slot"] = (service, service + 1)
    return dict(version=VERSIONS.index(magic) + 1, count=count, expected=expected, flags=flags,
                argument=argument, origin=origin,
                scan=scan, scan_hash=scan_hash, code=code, demand_pc=demand_pc, peer_pc=peer_pc,
                refresh=refresh, phase=opening_phase if opening_phase < 6 else None,
                elapsed_count=elapsed, vi=vi, devices=devices, rows=rows)


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def contrasts(data):
    rows = {(r["section"], r["phase"], r["visible"], r["age"], r["dirty"], r["route"], r["gap"]): r
            for r in data["rows"] if not r["flags"] and r["section"] != "release"}
    result = []
    for (section, selected_phase, visible, age, dirty, route, gap), d in rows.items():
        if not dirty:
            continue
        c = rows.get((section, selected_phase, visible, age, False, route, gap))
        if c is None:
            continue
        record = dict(section=section, phase=selected_phase, visible=visible, age=age, route=route, gap=gap,
                      first_dirty_minus_clean=d["demand_response"] - c["demand_response"],
                      successor_dirty_minus_clean=d["successor_response"] - c["successor_response"],
                      overlapping_demand_age=overlap(d["demand_age"], c["demand_age"]),
                      same_refresh_before=((d["refresh_before"] ^ c["refresh_before"]) & BANK) == 0,
                      same_refresh_after=((d["refresh_after"] ^ c["refresh_after"]) & BANK) == 0)
        if route != "prefix":
            record["overlapping_successor_age"] = overlap(d["successor_age"], c["successor_age"])
            record["same_successor_offer_phase"] = d["successor_offer_phase"] == c["successor_offer_phase"]
            clean_prefix = rows.get((section, selected_phase, visible, age, False, "prefix", 0))
            dirty_prefix = rows.get((section, selected_phase, visible, age, True, "prefix", 0))
            if clean_prefix is not None and dirty_prefix is not None:
                record["clean_pair_minus_prefix"] = c["demand_response"] - clean_prefix["demand_response"]
                record["dirty_pair_minus_prefix"] = d["demand_response"] - dirty_prefix["demand_response"]
        result.append(record)
    return result


def release_contrasts(data):
    matched = defaultdict(lambda: ([], []))
    for r in data["rows"]:
        if r["section"] == "release" and not r["flags"]:
            key = (r["line"], r["phase"], r["visible"], r["age"], bool(r["refresh_before"] & BANK))
            matched[key][r["dirty"]].append(r)
    for (line, phase, visible, age, bank), (clean, dirty) in sorted(matched.items()):
        for c, d in product(clean, dirty):
            yield dict(line=line, phase=phase, visible=visible, age=age, bank=bank,
                       openings=(c["opening"], d["opening"]),
                       first_dirty_minus_clean=d["demand_response"] - c["demand_response"],
                       same_refresh_after=((d["refresh_after"] ^ c["refresh_after"]) & BANK) == 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    args = parser.parse_args()
    data = decode(args.raw.read_bytes())
    data["contrasts"] = contrasts(data)
    if data["version"] == 4:
        data["release_contrasts"] = list(release_contrasts(data))
    print(json.dumps(data, indent=2))
    return int(data["flags"] != 0 or data["count"] != data["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
