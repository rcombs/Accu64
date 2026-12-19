#!/usr/bin/env python3
"""Decode #2433 parameters 5 and 6 (PSP1, CPU PIF access versus autonomous SP DMA)."""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import struct

MAGIC = 0x50535031
ARMS = ("dry-a", "pif", "mi", "dry-b")
TAPS = (1, 8, 18, 34, 58)
HEADER = struct.Struct(">32I")
ROW = struct.Struct(">48I")
EXPECTED_ROWS = {False: 336, True: 512}
IP2 = 0x400


def span(lo, hi):
    return (hi - lo) & 0xffffffff


def signed_span(lo, hi):
    return ((hi - lo + 0x80000000) & 0xffffffff) - 0x80000000


def decode(path):
    data = path.read_bytes()
    (magic, version, count, stride, flags, pc, entry, source, pif, vi, h, v, old,
     head, tail, si_dest, *si_packet) = HEADER.unpack_from(data)
    if (magic, version, stride, len(data)) != (MAGIC, 1, ROW.size, HEADER.size + count * ROW.size):
        raise ValueError(f"{path}: invalid PSP1 packet header or length")
    packet = dict(sha256=hashlib.sha256(data).hexdigest(), flags=flags, access_pc=pc,
                  rsp_entry=entry, sp_source=source, pif_word=pif, video=[vi, h, v],
                  old_tag=old, new_tags=[head, tail], si_destination=si_dest, si_packet=si_packet, rows=[])
    for words in ROW.iter_unpack(data[HEADER.size:]):
        (target, phase, edge_lo, edge_hi, ri_lo, ri_hi, release_lo, release_hi, open_, close, word,
         cause_before, cause_after, irq_lo, irq_hi, cause_open, cause_close, si_target, si_lo,
         si_hi, visit, arm, delay, row_flags, ri_after, status, cursor, mi, si,
         si_final, si_final_mi, si_settle_lo, si_settle_hi, *taps) = words
        packet["rows"].append(dict(
            visit=visit, arm=ARMS[arm], target=target, phase=phase, delay_iterations=delay,
            earliest_offer=delay * 9 // 4, flags=row_flags, ri=[ri_lo, ri_hi, ri_after],
            ri_edge=[edge_lo, edge_hi], release=[release_lo, release_hi], cpu=[open_, close],
            value=word, cause=[cause_before, cause_after], cause_bracket=[cause_open, cause_close], irq=[irq_lo, irq_hi],
            status=status, cursor=cursor, mi=mi, si_status=si,
            si_target=si_target, si_offer=[si_lo, si_hi] if si_target else None,
            si_settle=[si_settle_lo, si_settle_hi] if si_target else None,
            si_final_status=si_final, si_final_mi=si_final_mi,
            release_age=span(edge_hi, release_lo), release_width=span(release_lo, release_hi),
            opening=span(release_lo, open_), elapsed=span(open_, close),
            local={slot: taps[3 * index:3 * index + 3] for index, slot in enumerate(TAPS)}))
    return packet


def bounds(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def irq_age(row):
    return [signed_span(row["release"][1], row["irq"][0]), signed_span(row["release"][0], row["irq"][1])]


def signed_interval(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def irq_delta(active, control):
    if (active["cause"][1] | control["cause"][1]) & IP2:
        return None
    return signed_interval(irq_age(active), irq_age(control))


def summary(packet):
    rows = packet["rows"]
    cohorts = collections.defaultdict(dict)
    for row in rows:
        cohorts[row["visit"], row["phase"], row["delay_iterations"]][row["arm"]] = row
    contrasts = []
    for (visit, phase, delay), arms in sorted(cohorts.items()):
        if arms.keys() != set(ARMS) or any(row["flags"] for row in arms.values()):
            continue
        pif, mi, dry_a, dry_b = (arms[name] for name in ("pif", "mi", "dry-a", "dry-b"))
        openings = [r["opening"] for r in arms.values()]
        # The same nominal refresh phase still spans two sampled RI reads.
        # Report the realized release and CPU-opening brackets for every cohort.
        phases = [(r["release_age"], r["release_width"], span(*r["ri_edge"])) for r in arms.values()]
        settled_before_break = pif["local"][TAPS[-1]] == [*packet["new_tags"], 0]
        contrasts.append(dict(
            visit=visit, phase=phase, delay_iterations=delay, earliest_offer=pif["earliest_offer"],
            openings=bounds(openings), release_age=bounds(age for age, _, _ in phases),
            release_width=bounds(width for _, width, _ in phases),
            ri_edge_width=bounds(edge for _, _, edge in phases),
            pif_read=pif["elapsed"], pif_return_age=span(pif["release"][0], pif["cpu"][1]),
            pif_minus_mi=pif["elapsed"] - mi["elapsed"],
            pif_irq=irq_age(pif), mi_irq=irq_age(mi), dry_a_irq=irq_age(dry_a), dry_b_irq=irq_age(dry_b),
            pif_minus_mi_irq=irq_delta(pif, mi), pif_minus_dry_a_irq=irq_delta(pif, dry_a),
            dry_b_minus_dry_a_irq=irq_delta(dry_b, dry_a),
            si_status_after_aperture=pif["si_status"], si_only_status_after_aperture=dry_a["si_status"],
            dry_b_minus_dry_a=dry_b["elapsed"] - dry_a["elapsed"],
            irq_by_return=bool(pif["cause"][1] & IP2),
            cause_close_lag=span(pif["cpu"][1], pif["cause_bracket"][1]),
            offer_after_open=pif["earliest_offer"] > pif["opening"] + 4,
            settled_before_break=settled_before_break,
            changed_taps_vs_mi=[slot for slot in TAPS if pif["local"][slot] != mi["local"][slot]],
            changed_taps_vs_dry_a=[slot for slot in TAPS if pif["local"][slot] != dry_a["local"][slot]],
            changed_taps_between_dry=[slot for slot in TAPS if dry_a["local"][slot] != dry_b["local"][slot]]))
    interior = sum(pair["offer_after_open"] and pair["settled_before_break"] and
                   pair["irq_by_return"] and pair["cause_close_lag"] <= 16
                   for pair in contrasts)
    return dict(sha256=packet["sha256"], flags=packet["flags"], rd64b=bool(packet["si_destination"]),
                rows=len(rows), cohorts=len(contrasts),
                flagged_rows=[row for row in rows if row["flags"]],
                duration={arm: bounds(row["elapsed"] for row in rows if row["arm"] == arm and not row["flags"])
                          for arm in ARMS},
                interior=interior,
                contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true", help="summarize reciprocal cohorts and signed differences")
    parser.add_argument("--check", action="store_true", help="require a complete passing scope and an interior witness")
    parser.add_argument("packet", type=Path, nargs="+")
    args = parser.parse_args()
    records = []
    failures = []
    for path in args.packet:
        packet = decode(path)
        result = summary(packet)
        records.append(result if args.summary else packet)
        expected = EXPECTED_ROWS[result["rd64b"]]
        if args.check and (result["flags"] or result["rows"] != expected or
                           result["cohorts"] != expected // len(ARMS) or not result["interior"]):
            failures.append(str(path))
    print(json.dumps(records[0] if len(records) == 1 else records, indent=2))
    if failures:
        parser.exit(1, "Incomplete or failing scope: " + ", ".join(failures) + "\n")


if __name__ == "__main__":
    main()
