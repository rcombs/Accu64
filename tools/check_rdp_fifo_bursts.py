#!/usr/bin/env python3
"""Decode #1437 RFB1 and RFB2 mapped FIFO burst apertures."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_command_slots import FINAL_BYTES, IDLE, MI_DP, SHAPES, aperture
from check_rdp_fifo_credit import HEADER, ROW, compare, overlap

PADS = (6, 8, 9)
AGES = range(96, 161, 8)
SHAPE_IDS = (0, 4)
VISIT_ROWS = len(PADS) * len(AGES) * len(SHAPE_IDS)
COUNT = 2 * VISIT_ROWS
MILESTONES = (328, 408, 480)
ADDRESS_AGES = range(96, 145, 8)
ADDRESS_ARMS = ((8, 0), (6, 4), (8, 4))
ADDRESS_SLOTS = tuple((placement, pad, age, shape) for placement in (0, 1)
                      for age in ADDRESS_AGES for pad, shape in ADDRESS_ARMS)
ADDRESS_COUNT = 2 * len(ADDRESS_SLOTS)


def edge(points, offset):
    below = [p for p in points if p["frontier"] < offset]
    reached = [p for p in points if p["frontier"] >= offset]
    negative = max(below, key=lambda p: p["aperture"][0], default=None)
    positive = min(reached, key=lambda p: p["aperture"][1], default=None)
    bracket = [negative["aperture"][0] if negative else None,
               positive["aperture"][1] if positive else None]
    return dict(offset=offset, bracket=bracket,
                consistent=not (negative and positive and bracket[0] > bracket[1]),
                last_below=negative and negative["key"], first_reached=positive and positive["key"],
                observed_frontier=positive and positive["frontier"])


def elapsed(edges, start, stop):
    a = edges[start]
    b = edges[stop]
    if not a["consistent"] or not b["consistent"]:
        return None
    lo, hi = a["bracket"]
    end_lo, end_hi = b["bracket"]
    return [end_lo - hi if end_lo is not None and hi is not None else None,
            end_hi - lo if end_hi is not None and lo is not None else None]


def summarize(rows):
    groups = defaultdict(list)
    pairs, pad_pairs = [], []
    lookup = {}
    for row in rows:
        visit, pad, shape, age = (row[f] for f in ("visit", "leading", "shape", "age"))
        groups[visit, pad, shape].append(row)
        lookup[visit, pad, shape, age] = row

    for (visit, pad, shape, age), row in lookup.items():
        if shape != "nop":
            if nop := lookup.get((visit, pad, "nop", age)):
                pairs.append(dict(visit=visit, leading=pad, age=age, comparison=compare(row, nop)))
        if pad != PADS[0]:
            if first := lookup.get((visit, PADS[0], shape, age)):
                pad_pairs.append(dict(visit=visit, leading=pad, shape=shape, age=age,
                                      comparison=compare(row, first)))

    curves = []
    for (visit, pad, shape), points in groups.items():
        edges = {offset: edge(points, offset) for offset in MILESTONES}
        curves.append(dict(visit=visit, leading=pad, shape=shape, milestones=list(edges.values()),
                           fifth_to_sixth=elapsed(edges, 328, 408),
                           sixth_first_to_last=elapsed(edges, 408, 480)))
    return dict(curves=curves, draw_minus_nop=pairs, pad_minus_six=pad_pairs)


def edge_comparison(a, b):
    if not a["consistent"] or not b["consistent"]:
        return None
    alo, ahi = a["bracket"]
    blo, bhi = b["bracket"]
    return [alo - bhi if alo is not None and bhi is not None else None,
            ahi - blo if ahi is not None and blo is not None else None]


def summarize_address(rows):
    groups, inert = defaultdict(list), {}
    for row in rows:
        arm = 0 if row["shape"] == "nop" else row["leading"]
        groups[row["visit"], row["placement"], arm].append(row)
        if not arm:
            inert[row["visit"], row["placement"], row["age"]] = row
    curves = {key: {offset: edge(points, offset) for offset in MILESTONES}
              for key, points in groups.items()}
    contrasts = (
        ("same_triangle_address", (0, 8), (1, 6)),
        ("shift_start_six", (1, 6), (0, 6)),
        ("shift_start_eight", (1, 8), (0, 8)),
        ("pad_at_early_start", (0, 8), (0, 6)),
        ("pad_at_late_start", (1, 8), (1, 6)),
        ("shift_inert", (1, 0), (0, 0)),
        ("draw_minus_inert_early_six", (0, 6), (0, 0)),
        ("draw_minus_inert_early_eight", (0, 8), (0, 0)),
        ("draw_minus_inert_late_six", (1, 6), (1, 0)),
        ("draw_minus_inert_late_eight", (1, 8), (1, 0)),
    )
    pairs = []
    for visit in (0, 1):
        for name, left, right in contrasts:
            a, b = (visit, *left), (visit, *right)
            if a not in curves or b not in curves:
                continue
            other = {row["age"]: row for row in groups[b]}
            samples = []
            for row in groups[a]:
                age = row["age"]
                if age not in other:
                    continue
                pair = compare(row, other[age])
                sample = dict(age=age, comparison=pair)
                samples.append(sample)
                if pair and left[1] and right[1]:
                    nop_a, nop_b = inert.get((visit, left[0], age)), inert.get((visit, right[0], age))
                    control = compare(nop_a, nop_b) if nop_a and nop_b else None
                    if control and (common := overlap(pair["common"], control["common"])):
                        sample["minus_inert"] = dict(common=common,
                                                     signed_bytes=pair["signed_bytes"] - control["signed_bytes"])
            milestones = {offset: edge_comparison(curves[a][offset], curves[b][offset]) for offset in MILESTONES}
            pairs.append(dict(visit=visit, contrast=name, samples=samples, signed_edges=milestones))
    return dict(curves=[
        dict(visit=visit, placement=placement, arm=arm, milestones=list(edges.values()),
             fifth_to_sixth=elapsed(edges, 328, 408), sixth_first_to_last=elapsed(edges, 408, 480))
        for (visit, placement, arm), edges in curves.items()
    ], address_pairs=pairs)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RFB packet")
    (magic, version, count, complete, flags, stride, aligned, shifted, color, depth, texture,
     texture_hash, code, vi, h_start, v_start, sp, ai_len, pi_si, cases) = HEADER.unpack_from(raw)
    crossed = magic == 0x52464232
    visit_rows = len(ADDRESS_SLOTS) if crossed else VISIT_ROWS
    if (magic not in (0x52464231, 0x52464232) or len(raw) != HEADER.size + 2 * visit_rows * ROW.size or
            (version, count, stride, cases) != (1, 2 * visit_rows, ROW.size, 4 if crossed else len(PADS)) or
            shifted != (aligned + 16 if crossed else 0)):
        raise ValueError("Invalid RFB header")
    errors, rows, surfaces, commands = [], [], {}, {}
    if (vi, h_start, v_start) != (0, 0, 0x03ff0000) or sp & 0xd != 1 or ai_len or pi_si:
        errors.append("VI or device setup")
    if aligned & 0x7ff != (0x100 if crossed else 0):
        errors.append("START placement")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, key = divmod(i, visit_rows)
        start, initial, extension, extension_age, age, observer, pixel, final = words[:8]
        gate, offer = words[8], words[9:11]
        reads = tuple(words[j:j + 3] for j in range(13, 25, 3))
        seq, bits, shape, plan, tap, cmd, ch, zh = words[25:33]
        current, end, status, mi, ack, *surface = words[33:42]
        pad, placement, next_page, settled = words[42:]
        if not seq:
            continue
        expected = key + 1 if not visit else count - key
        arm = (ADDRESS_SLOTS[key] if crossed else
               (0, PADS[key // (len(AGES) * 2)], AGES[key // 2 % len(AGES)], SHAPE_IDS[key % 2]))
        if seq != expected or (placement, pad, age, shape) != arm or bits:
            errors.append(f"{visit}/{key}: visit order, arm or guest flags")
        expected_start = shifted if placement else aligned
        if (start != expected_start or next_page != (aligned & ~0x7ff) + 2048 or initial != final
                or final - start != FINAL_BYTES + 8 * pad or (crossed and start + 480 > next_page)
                or any((extension, extension_age, observer, pixel, plan, tap, settled))):
            errors.append(f"{visit}/{key}: single END or list placement")
        if current != final or end != final or status & IDLE or not mi & MI_DP or ack & MI_DP:
            errors.append(f"{visit}/{key}: terminal CURRENT, status or IRQ")
        frontier, accepted = reads[0][1] - start, reads[2][1]
        if frontier < 0 or frontier > final - start or frontier % 8 or accepted != final:
            errors.append(f"{visit}/{key}: bounded CURRENT or accepted END")
        if surfaces.setdefault(shape, (ch, zh, surface)) != (ch, zh, surface) or (
            commands.setdefault((pad, shape), cmd) != cmd
        ):
            errors.append(f"{visit}/{key}: command or render drift")
        rows.append(dict(visit=visit, key=key, sequence=seq, flags=bits, shape=SHAPES[shape],
                         leading=pad, start=start, next_page=next_page, end=final, age=age,
                         gate=gate, offer=offer, reads=reads, aperture=aperture(reads[0], offer),
                         frontier=frontier, status=reads[1][1], accepted_end=accepted, raw_mi=reads[3][1],
                         terminal=dict(current=current, end=end, status=status, mi=mi, ack=ack,
                                       first_color=surface[0], last_color=surface[1],
                                       first_z=surface[2], last_z=surface[3]),
                         hashes=dict(commands=cmd, color=ch, depth=zh)))
        if crossed:
            rows[-1]["placement"] = placement
            rows[-1]["triangle"] = start + 8 * pad if shape else None
    if complete != len(rows):
        errors.append("Completion count")
    result = dict(sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags, errors=errors,
                  placement=dict(aligned=aligned, color=color, depth=depth, texture=texture, code=code),
                  texture_hash=texture_hash, vi=[vi, h_start, v_start], devices=[sp, ai_len, pi_si],
                  rows=rows)
    if crossed:
        result["profile"] = "RFB2"
        result["placement"]["shifted"] = shifted
        result.update(summarize_address(rows))
    else:
        result.update(summarize(rows))
    return result


def reference_comparison(candidate, reference):
    """Compare reciprocal visits only where the offer-relative brackets intersect."""
    crossed = candidate.get("profile") == "RFB2"
    if candidate.get("profile") != reference.get("profile"):
        raise ValueError("Compare captures from the same RFB scope")

    def appointments(report):
        if crossed:
            return {(r["visit"], r["placement"], r["leading"], r["age"], r["shape"]): r for r in report["rows"]}
        return {(r["visit"], r["leading"], r["age"], r["shape"]): r for r in report["rows"]}

    physical = appointments(reference)
    native = appointments(candidate)
    rows, quartets = [], []
    for key in sorted(native.keys() & physical.keys()):
        cur, ref = native[key], physical[key]
        pair = compare(cur, ref)
        rows.append(dict(key=key, comparison=pair))
        if cur["shape"] == "nop" or not pair:
            continue
        inert_key = (*key[:2], 8, key[3], "nop") if crossed else (*key[:-1], "nop")
        if inert_key not in native or inert_key not in physical:
            continue
        cur_nop, ref_nop = native[inert_key], physical[inert_key]
        common = overlap(cur_nop["aperture"], ref_nop["aperture"])
        if common and (shared := overlap(pair["common"], common)):
            cur_delta = cur["frontier"] - cur_nop["frontier"]
            ref_delta = ref["frontier"] - ref_nop["frontier"]
            quartets.append(dict(key=key, common=shared, candidate_draw_minus_nop=cur_delta,
                                 reference_draw_minus_nop=ref_delta, signed_bytes=cur_delta - ref_delta))
    return dict(sha256=reference["sha256"], candidate_minus_reference=rows, matched_quartets=quartets)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete visits and a passing guest")
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="add a phase-matched comparison with a complete hardware packet")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.reference:
        references = [decode(path.read_bytes()) for path in args.reference]
        if any(ref["flags"] or ref["errors"] or ref["complete"] != ref["count"] for ref in references):
            parser.error("--reference requires a complete passing hardware packet")
        data["reference_comparisons"] = [reference_comparison(data, ref) for ref in references]
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["flags"] or data["errors"] or data["complete"] != data["count"]))


if __name__ == "__main__":
    raise SystemExit(main())
