#!/usr/bin/env python3
"""Decode #1434 single-demand trials and their signed Count contrasts."""

import argparse
import hashlib
from itertools import combinations
import json
from pathlib import Path
import struct

from check_rsp_wide_imem import decode_context, delta, subtract
from check_rsp_wide_observer import SAMPLES, window

HEADER = struct.Struct(">16I")
TRIAL = struct.Struct(">87I")
OPERATIONS = ("load", "dma-off", "register", "cursor", "cursor-off")
DENSE_OPS = (0, 1, 3, 4)
DENSE_FIRST, DENSE_LAST = 288, 314
DENSE_ARMS = (DENSE_LAST - DENSE_FIRST + 1) * len(DENSE_OPS)
DENSE_STARTS = {b"WIS3": DENSE_FIRST, b"WIS4": 282}
PHASES = 13
ARMS = 6 * PHASES + 2
ORIGINAL_TOTAL = 4 * ARMS
CURSOR_DELAYS = (224, 248, 280, 296, 304, 320, 332, 344, 464, 488, 512, 560, 624)
TOTAL = ORIGINAL_TOTAL + 4 * len(CURSOR_DELAYS)
CROSSOVER_PHASES = (0, 6, 12)
CROSSOVER_PAIRS = (
    (0x276a40, 0x270a40), (0x676a40, 0x570a40),
    (0x276a40, 0x570a40), (0x676a40, 0x270a40),
    (0x270a40, 0x276a40), (0x570a40, 0x676a40),
    (0x476a40, 0x270a40), (0x476a40, 0x570a40),
)
CROSSOVER_ARMS = 2 * len(CROSSOVER_PHASES) * len(CROSSOVER_PAIRS)
PREDECESSOR_TARGETS = (0x1a6a40, 0x1e6a40, 0x276a40, 0x3fea40, 0x400a40, 0x476a40, 0x676a40)
PREDECESSOR_PAIRS = tuple((target, 0x570a40) for target in PREDECESSOR_TARGETS for _ in range(2))
PREDECESSOR_ARMS = 2 * len(CROSSOVER_PHASES) * len(PREDECESSOR_PAIRS)
PACKET_TOTALS = {b"WIS1": ORIGINAL_TOTAL, b"WIS2": TOTAL,
                 b"WIX1": 2 * CROSSOVER_ARMS, b"WIX2": 2 * PREDECESSOR_ARMS,
                 **dict.fromkeys(DENSE_STARTS, 4 * DENSE_ARMS)}
SINGLE_FIELDS = ("prime", "dirty_xor", "terminal_lo", "terminal_cause", "terminal_hi",
                 "pre_tag_first", "pre_tag_last", "pre_cause", "pre_count", "post_cause", "post_count")
GUARDS = ("mem_before", "rd_before", "wr_before", "tag_after", "neighbor_tag",
          "result", "victim_word", "copied_word", "guard_errors")


def aperture(lo, hi, reference):
    return [delta(lo, reference[1]), delta(hi, reference[0])]


def decode(raw):
    version = raw[:4]
    expected_total = PACKET_TOTALS.get(version)
    if expected_total is None or len(raw) != HEADER.size + expected_total * TRIAL.size:
        raise ValueError("Invalid single-demand packet size")
    dense = version in DENSE_STARTS
    source_phase = 0x370 if version == b"WIS4" else 0x330
    (_, stride, total, done, failed, local, length, source, pc, line, code, demand_pc,
     ctrl, h_start, v_start, width) = HEADER.unpack_from(raw)
    if (stride != TRIAL.size or total != expected_total or done > total
            or (local, length, line) != (0x1080, 0xf80, 192) or source & 0x7ff != source_phase
            or code & 31 or demand_pc & 3 or not code <= demand_pc < code + 0x1000):
        raise ValueError("Invalid single-demand header")
    if done and (h_start, v_start, width) != (0, 0x03ff0000, 320):
        raise ValueError("Unexpected single-demand VI state")

    rows = []
    for i in range(done):
        r = TRIAL.unpack_from(raw, HEADER.size + i * stride)
        placement, op, dirty, target, victim, delay = r[:6]
        ctx = list(r[6:46])
        page = source - source_phase
        if version in (b"WIX1", b"WIX2"):
            arms = expected_total // 2
            visit, key = divmod(i, arms)
            if visit:
                key = arms - 1 - key
            expected_placement, arm = divmod(key, 2 * len(CROSSOVER_PHASES))
            index, expected_dirty = divmod(arm, 2)
            expected_phase, expected_op = CROSSOVER_PHASES[index], 1
            expected_delay = 288 + 2 * expected_phase
            expected_addresses = PREDECESSOR_PAIRS if version == b"WIX2" else CROSSOVER_PAIRS
        else:
            sweep = not dense and i >= ORIGINAL_TOTAL
            arms = DENSE_ARMS if dense else len(CURSOR_DELAYS) if sweep else ARMS
            visit, key = divmod(i - ORIGINAL_TOTAL if sweep else i, 2 * arms)
            if visit:
                key = 2 * arms - 1 - key
            expected_placement, arm = divmod(key, arms)
            if dense:
                expected_phase, arm_kind = divmod(arm, len(DENSE_OPS))
                expected_op, expected_dirty = DENSE_OPS[arm_kind], 0
                expected_delay = DENSE_STARTS[version] + expected_phase
            elif sweep:
                expected_phase, expected_dirty, expected_op = PHASES + arm, 0, 3
                expected_delay = CURSOR_DELAYS[arm]
            else:
                if arm < 6 * PHASES:
                    expected_phase, kind = divmod(arm, 6)
                    expected_dirty, expected_op = divmod(kind, 3)
                else:
                    expected_phase = 0 if arm == ARMS - 2 else PHASES - 1
                    expected_dirty, expected_op = 0, 3
                expected_delay = 288 + 2 * expected_phase
            expected_addresses = ((page + 0x6a40, page + 0x0a40), (0x676a40, 0x570a40))
        if (placement, op, dirty, (target, victim), delay, ctx[0], ctx[1], ctx[3], ctx[4]) != (
                expected_placement, expected_op, expected_dirty, expected_addresses[expected_placement],
                expected_delay, visit, expected_phase, source, 512):
            raise ValueError(f"Unexpected single-demand visit order or layout at row {i}")

        # The context ABI comes from WIM1. Its phase ordinal selects one
        # of that fixture's two source alignments. Use this scope's source.
        ctx[1] = 0
        row = decode_context(ctx)
        sample = dict(zip(SAMPLES + SINGLE_FIELDS, r[46:78], strict=True))
        guards = dict(zip(GUARDS, r[78:], strict=True))
        row.update(placement=placement, operation=OPERATIONS[op], dirty=bool(dirty), phase=source_phase,
                   phase_index=expected_phase, target=target, victim=victim, delay=delay,
                   sample=sample, guards=guards)
        if sample["reads"]:
            opening, close = sample["last_open"], sample["last_close"]
            row.update(opening_from_beam=aperture(opening, opening, row["beam"]),
                       opening_from_release=window(row, "last_open", "last_open"),
                       access_from_release=window(row, "last_open", "last_close"),
                       access_count=delta(close, opening))
            if dense:
                row.update(opening_from_release_start=delta(opening, row["release"][0]),
                           close_from_release_start=delta(close, row["release"][0]),
                           closing_from_release=aperture(close, close, row["release"]))
        if version == b"WIX2":
            prior_open = sample.pop("busy_lo")
            prior_close = sample.pop("first_open")
            value = sample.pop("max_gate_delay") ^ 0x4ca7
            row.update(predecessor="same-page" if placement & 1 else "disjoint",
                       predecessor_address=target + 0x100 if placement & 1 else 0x226b40,
                       predecessor_open=prior_open, predecessor_close=prior_close,
                       predecessor_value=value,
                       predecessor_count=delta(prior_close, prior_open),
                       predecessor_opening_from_beam=aperture(prior_open, prior_open, row["beam"]),
                       predecessor_opening_from_release=aperture(prior_open, prior_open, row["release"]),
                       predecessor_to_demand=delta(sample["last_open"], prior_close))
        if sample["cause"] & 0x400:
            row["release_to_ip2"] = window(row, "irq_lo", "irq_hi")
        if op in (3, 4):
            row["cursor_advance"] = guards["result"] - source
            row["cursor_interior"] = op == 3 and 0 < row["cursor_advance"] < length
            if dense and op == 3:
                row["cursor_from_page_end"] = guards["result"] - (page + 0x800)
        rows.append(row)

    return dict(sha256=hashlib.sha256(raw).hexdigest(), packet=version.decode("ascii"), trials=total,
                count=done, failed=failed, local=local,
                length=length, source=source, terminal_pc=pc, halfline=line, code=code, demand_pc=demand_pc,
                vi=dict(control=ctrl, h_start=h_start, v_start=v_start, width=width), rows=rows,
                cursor_milestones=cursor_milestones(rows, source, length, dense))


def cursor_milestones(rows, source, length, dense=False):
    overlap = (source & ~0x7ff) + 0xa40
    first_page = (source + 0x800) & ~0x7ff
    targets = dict(first_source_page=first_page, overlapping_word=overlap,
                   past_overlapping_word=overlap + 8, last_source_page=first_page + 0x800,
                   terminal=source + length)
    if dense:
        targets.update(page_plus_512=first_page + 0x200, page_plus_640=first_page + 0x280)
    groups = {}
    for row in rows:
        if row["operation"] == "cursor" and "access_from_release" in row and not row["flags"]:
            groups.setdefault((row["visit"], row["placement"]), []).append(row)

    def sample(row):
        return dict(delay=row["delay"], address=row["guards"]["result"], count=row["access_from_release"])

    output = []
    for (visit, placement), group in sorted(groups.items()):
        group.sort(key=lambda row: row["delay"])
        milestones = {}
        for name, address in targets.items():
            below = [row for row in group if row["guards"]["result"] < address]
            at_or_above = [row for row in group if row["guards"]["result"] >= address]
            lower = max(below, key=lambda row: row["access_from_release"][0], default=None)
            upper = min(at_or_above, key=lambda row: row["access_from_release"][1], default=None)
            interleaved = bool(below and at_or_above and below[-1]["delay"] > at_or_above[0]["delay"])
            bracket = None
            if lower and upper and not interleaved:
                lo, hi = lower["access_from_release"][0], upper["access_from_release"][1]
                if lo <= hi:
                    bracket = [lo, hi]
            milestones[name] = dict(address=address, last_below=sample(lower) if lower else None,
                                    first_at_or_above=sample(upper) if upper else None,
                                    interleaved=interleaved, bracket=bracket)
        output.append(dict(visit=visit, placement=placement, milestones=milestones))
    return output


def key(row):
    return tuple(row[field] for field in ("visit", "placement", "phase_index", "dirty", "operation"))


def intersection(rows, field):
    if not all(field in row for row in rows):
        return None
    lo = max(row[field][0] for row in rows)
    hi = min(row[field][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def opening_match(rows):
    fields = ("release_age", "opening_from_beam", "opening_from_release")
    common = {field: intersection(rows, field) for field in fields}
    phase_match = all(value is not None for value in common.values())
    phase_match &= len({row["release_line"] & 0x3fe for row in rows}) == 1
    return dict(cohort=[key(row) for row in rows], phase_match=phase_match, intersection=common)


def contrast(*terms):
    rows = [row for _, row in terms]
    result = opening_match(rows)
    if all("access_count" in row for row in rows):
        result["access_count"] = sum(sign * row["access_count"] for sign, row in terms)
    if all("cursor_advance" in row for row in rows):
        result["cursor_bytes"] = sum(sign * row["cursor_advance"] for sign, row in terms)
    if all("release_to_ip2" in row for row in rows):
        result["release_to_ip2"] = [0, 0]
        for sign, row in terms:
            span = row["release_to_ip2"]
            result["release_to_ip2"] = ([result["release_to_ip2"][i] + span[i] for i in range(2)]
                                        if sign > 0 else subtract(result["release_to_ip2"], span))
    return result


def crossover_contrasts(rows):
    groups = {}
    for row in rows:
        groups.setdefault((row["visit"], row["phase_index"]), []).append(row)

    output = []
    for (visit, phase), cohort in groups.items():
        index = {(r["target"], r["victim"], r["dirty"]): r for r in cohort}
        for a, b in combinations(sorted(cohort, key=lambda r: (r["target"], r["victim"], r["dirty"])), 2):
            same_target = a["target"] == b["target"]
            same_victim = a["victim"] == b["victim"]
            if same_target and same_victim:
                kind = "dirty_minus_clean"
            elif a["dirty"] == b["dirty"] and same_victim:
                kind = "higher_demand_minus_lower"
            elif a["dirty"] == b["dirty"] and same_target:
                kind = "higher_victim_minus_lower"
            else:
                continue
            output.append(dict(kind=kind, visit=visit, phase_index=phase,
                               addresses=[[r["target"], r["victim"]] for r in (b, a)],
                               dirty=[b["dirty"], a["dirty"]], **contrast((1, b), (-1, a))))
        for dirty in (False, True):
            # Compare the demand shift with the high victim against the
            # demand shift with the low victim, at a common measured opening.
            pair = [index.get((*address, dirty)) for address in CROSSOVER_PAIRS[:4]]
            if all(row is not None for row in pair):
                low_low, high_high, low_high, high_low = pair
                output.append(dict(kind="demand_by_victim", visit=visit, phase_index=phase, dirty=dirty,
                                   **contrast((1, high_high), (-1, low_high), (-1, high_low), (1, low_low))))
    return output


def predecessor_contrasts(rows):
    groups = {}
    for row in rows:
        if not row["flags"]:
            group = groups.setdefault((row["visit"], row["phase_index"]), [])
            group.append(row)

    output = []
    for (visit, phase), group in groups.items():
        for a, b in combinations(sorted(group, key=lambda r: (r["target"], r["placement"], r["dirty"])), 2):
            if a["target"] == b["target"] and a["dirty"] == b["dirty"]:
                kind = "same_page_minus_disjoint"
            elif a["placement"] == b["placement"]:
                kind = "dirty_minus_clean"
            elif a["target"] != b["target"] and a["dirty"] == b["dirty"] and a["predecessor"] == b["predecessor"]:
                kind = "higher_demand_minus_lower"
            else:
                continue
            output.append(dict(kind=kind, visit=visit, phase_index=phase,
                               targets=[b["target"], a["target"]],
                               predecessors=[b["predecessor_address"], a["predecessor_address"]],
                               dirty=[b["dirty"], a["dirty"]],
                               predecessor_count=b["predecessor_count"] - a["predecessor_count"],
                               predecessor_to_demand=[b["predecessor_to_demand"], a["predecessor_to_demand"]],
                               **contrast((1, b), (-1, a))))
    return output


def comparisons(decoded, references):
    rows = {key(row): row for row in decoded["rows"]}
    paired = []
    for (visit, place, phase, dirty, op), row in rows.items():
        if decoded["packet"] in ("WIX1", "WIX2") or op not in ("load", "dma-off"):
            continue
        base = visit, place, phase
        terms = {}
        if op == "load":
            for name, control in (("live_minus_off", "dma-off"), ("load_minus_register", "register")):
                terms[name] = ((1, row), (-1, rows.get((*base, dirty, control))))
        if dirty:
            terms["dirty_minus_clean"] = ((1, row), (-1, rows.get((*base, False, op))))
            if op == "load":
                terms["dma_by_dirty"] = (*terms["dirty_minus_clean"],
                                         (-1, rows.get((*base, True, "dma-off"))),
                                         (1, rows.get((*base, False, "dma-off"))))
        if place:
            terms["separated_minus_overlap"] = ((1, row), (-1, rows.get((visit, 0, phase, dirty, op))))
        for name, group in terms.items():
            if all(witness is not None for _, witness in group):
                paired.append(dict(kind=name, **contrast(*group)))
    reference_comparisons = []
    dense = decoded["packet"].encode("ascii") in DENSE_STARTS
    for ref in references:
        ref_dense = ref["packet"].encode("ascii") in DENSE_STARTS
        comparable = not (dense or ref_dense) or decoded["packet"] == ref["packet"]
        matches = []
        if comparable:
            for old in ref["rows"]:
                current = rows.get(key(old))
                if current and (current["target"], current["victim"]) == (old["target"], old["victim"]):
                    matches.append(contrast((1, current), (-1, old)))
        reference_comparisons.append(dict(sha256=ref["sha256"], residuals=matches))
    if decoded["packet"] == "WIX1":
        paired = crossover_contrasts(rows.values())
    elif decoded["packet"] == "WIX2":
        paired = predecessor_contrasts(rows.values())
    result = dict(paired=paired, capture_minus_reference=reference_comparisons)
    if dense:
        cohorts = dense_cohorts(rows)
        result["dense_cohorts"] = cohorts
        result["dense_placement_interactions"] = list(dense_placements(rows, cohorts))
        result["source_phase_comparisons"] = [
            dict(sha256=ref["sha256"], rows=list(source_phase_comparisons(rows, cohorts, ref)))
            for ref in references if {decoded["packet"], ref["packet"]} == {"WIS3", "WIS4"}
        ]
    return result


def dense_cohorts(rows):
    output = []
    for (visit, place, phase, dirty, op), live in rows.items():
        if op != "load":
            continue
        group = [rows.get((visit, place, phase, dirty, which)) for which in
                 ("load", "dma-off", "cursor", "cursor-off")]
        if any(row is None or row["flags"] or "access_count" not in row for row in group):
            continue
        live, off, cursor, cursor_off = group
        pair = contrast((1, live), (-1, off))
        live_tap = opening_match((live, cursor))
        dry_tap = opening_match((live, cursor_off))
        output.append(dict(visit=visit, placement=place, delay=live["delay"],
                           demand_opening=live["opening_from_release"],
                           open_from_release_start=[row["opening_from_release_start"] for row in group],
                           same_start_offset=len({row["opening_from_release_start"] for row in group}) == 1,
                           common=opening_match(group),
                           signed_count=pair["access_count"], demand_pair=pair,
                           cursor_tap=live_tap, dry_tap=dry_tap,
                           live_address=cursor["guards"]["result"], dry_address=cursor_off["guards"]["result"],
                           advance=cursor["cursor_advance"], from_page_end=cursor["cursor_from_page_end"]))
    return output


def dense_placements(rows, cohorts):
    local = {(group["visit"], group["delay"]): group for group in cohorts if group["placement"] == 0}
    for remapped in cohorts:
        original = local.get((remapped["visit"], remapped["delay"]))
        if remapped["placement"] != 1 or original is None:
            continue
        terms = original["common"]["cohort"] + remapped["common"]["cohort"]
        result = opening_match([rows[term] for term in terms])
        result.update(visit=remapped["visit"], delay=remapped["delay"],
                            signed_count=remapped["signed_count"] - original["signed_count"])
        yield result


def source_phase_comparisons(rows, cohorts, ref):
    """Pair source starts at the same programmed delay and test actual overlap."""
    prior_rows = {key(row): row for row in ref["rows"]}
    prior = {(group["visit"], group["placement"], group["delay"]): group
             for group in dense_cohorts(prior_rows)}
    for group in cohorts:
        visit, placement, delay = (group[field] for field in ("visit", "placement", "delay"))
        other = prior.get((visit, placement, delay))
        if other is None:
            continue
        match = opening_match([rows[term] for term in group["common"]["cohort"]] +
                              [prior_rows[term] for term in other["common"]["cohort"]])
        yield dict(visit=visit, placement=placement, delay=delay,
                   **match, signed_count=group["signed_count"] - other["signed_count"],
                   cursor_advance_difference=group["advance"] - other["advance"],
                   cursor_page_difference=group["from_page_end"] - other["from_page_end"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="require all guest guards and visits")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    result["comparisons"] = comparisons(result, [decode(path.read_bytes()) for path in args.reference])
    print(json.dumps(result, indent=2))
    return int(args.check and (result["count"] != result["trials"] or result["failed"] != 0))


if __name__ == "__main__":
    raise SystemExit(main())
