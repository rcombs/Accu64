#!/usr/bin/env python3
"""Decode the quiet #4001 victim and successor phase sweep."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_visible_dirty_read import delta, phase

HEADER = struct.Struct(">28I")
ROW = struct.Struct(">46I")
GEOMETRIES = (
    "prefix", "same", "other", "resident", "victim-row", "other-row-same-index",
    "sibling-demand", "sibling-victim", "sibling-row",
)


def decode(raw):
    (magic, version, profile, count, expected, flags, stride, origin, code, demand_pc, peer_pc,
     demand, prime, refresh, *tail) = HEADER.unpack_from(raw)
    if (magic != int.from_bytes(b"QPR1", "big") or version != 1 or profile not in (7, 8, 9)
            or stride != ROW.size or len(raw) != HEADER.size + count * stride or count > expected):
        raise ValueError("incorrect quiet-peer packet header or length")
    video = tail[:4]
    bank_count, *bank = tail[4:]
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        (geometry, age, line, dirty, gap, wanted, bad, victim, peer, victim_word, lead, response,
         peer_phase, pre_tag, peer_pre_tag, edge_lo, edge_hi, beam, ri_before, prime_open, prime_close,
         open_a, open_b, open_c, peer_a, peer_b, peer_c, close_a, close_b, close_c, word, peer_word,
         prime_word, post_tag, peer_post_tag, beam_after, ri_after, clear_cause, rise_cause,
         demand_b, demand_c, demand_d, before_lo, before_hi, after_lo, after_hi) = values
        opening = (open_a, open_b, open_c)
        successor = (peer_a, peer_b, peer_c)
        realized = phase(opening, origin) if open_b != open_a else None
        rows.append(dict(
            index=i, geometry=GEOMETRIES[geometry], age=age, line=line, dirty=bool(dirty), gap=gap,
            requested_phase=wanted, opening_phase=realized, half=delta(open_b, open_a) - 1,
            lead_issue_phase=(realized + 1) % 6 if realized is not None else None,
            peer_issue_phase=peer_phase if geometry else None, flags=bad, victim=victim, peer=peer,
            victim_word=victim_word, lead_clocks=lead, peer_clocks=response if geometry else None,
            pre_tags=(pre_tag, peer_pre_tag), post_tags=(post_tag, peer_post_tag),
            edge=(edge_lo, edge_hi), beam=(beam, beam_after), cause=(clear_cause, rise_cause),
            ri=(ri_before, ri_after), bank_before=(before_lo, before_hi), bank_after=(after_lo, after_hi),
            bank_span=delta(after_hi, before_lo), primer=(prime_open, prime_close), opening=opening,
            successor=successor if geometry else None, close=(close_a, close_b, close_c),
            word=word, peer_word=peer_word if geometry else None, prime_word=prime_word,
            demand_tail=(demand_b, demand_c, demand_d),
        ))
    return dict(profile=profile, count=count, expected=expected, flags=flags, origin=origin,
                code=code, demand_pc=demand_pc, peer_pc=peer_pc, demand=demand, prime=prime, refresh=refresh,
                video=video, bank_edges=list(zip(bank[:3], bank[3:6], bank[6:], strict=True))[:bank_count],
                rows=rows)


def contrasts(packet):
    def coordinate(row):
        return (row["geometry"], row["age"], row["gap"], row["line"], row["requested_phase"])

    clean = {coordinate(row): row for row in packet["rows"] if not row["dirty"]}
    pairs = []
    for dirty in (row for row in packet["rows"] if row["dirty"]):
        c = clean.get(coordinate(dirty))
        if c is None:
            continue
        peers = (c["peer_clocks"], dirty["peer_clocks"])
        pairs.append(dict(
            geometry=c["geometry"], age=c["age"], gap=c["gap"], line=c["line"],
            phase=tuple(row["opening_phase"] for row in (c, dirty)),
            peer_phase=tuple(row["peer_issue_phase"] for row in (c, dirty)),
            refresh_free=not (c["flags"] | dirty["flags"]),
            lead_dirty_minus_clean=dirty["lead_clocks"] - c["lead_clocks"],
            peer_dirty_minus_clean=peers[1] - peers[0] if None not in peers else None,
        ))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        packet = decode(path.read_bytes())
        packet["contrasts"] = contrasts(packet)
        packet["path"] = str(path)
        packets.append(packet)
        failures = Counter(r["flags"] for r in packet["rows"] if r["flags"])
        print(f"{path} {packet['count']}/{packet['expected']} flags={packet['flags']:#x} {dict(failures)}")
        for age in (240, 984):
            for geometry in GEOMETRIES:
                rows = [r for r in packet["rows"] if r["age"] == age and r["geometry"] == geometry]
                if not rows:
                    continue
                matrix = sorted((r["gap"], r["dirty"], r["lead_clocks"], r["peer_clocks"],
                                 r["peer_issue_phase"], r["flags"]) for r in rows)
                print(age, geometry, matrix)
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(any(p["flags"] or p["count"] != p["expected"] for p in packets))


if __name__ == "__main__":
    raise SystemExit(main())
