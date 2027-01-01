#!/usr/bin/env python3
"""Decode SPC1's halted-SP CLOCK and Count sweep."""

import argparse
import hashlib
import json
from pathlib import Path
from struct import Struct

from check_dpc_clock_epoch import CLOCK_MASK, COUNT_MASK, exact, half, reference
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROW = Struct(">42I")
FULL_PROBES = tuple(range(11))
COMPACT_PROBES = (0, 1, 2, 5, 6, 7, 10)
PAIR_SLOTS = ((0, 0), (1, 0), (2, 0), (3, 0), (4, 0), (1, 2), (1, 3), (2, 3), (3, 4))
GAP_SLOTS = PAIR_SLOTS + ((2, 4), (0, 0), (2, 0), (4, 0), (2, 4))
COUNT_SHAM = len(PAIR_SLOTS) + 1


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SPC1 header")
    magic, version, argument, planned, complete, flags, stride, origin, *setup = HEADER.unpack_from(raw)
    if version in (2, 4):
        return decode_pairs(raw, mailbox)
    paired_default = version in (3, 5)
    probes = FULL_PROBES if argument or planned == 1056 else COMPACT_PROBES
    arms = 4 * len(probes)
    cells = 2 * 6 * arms
    pair_slots = GAP_SLOTS if version == 5 else PAIR_SLOTS
    pair_cells = 12 * len(pair_slots)
    expected = 2 * cells + (pair_cells if paired_default else 0)
    if (magic != b"SPC1" or version not in (1, 3, 5) or argument not in range(5) or (paired_default and argument)
            or planned != expected
            or complete > planned or stride != ROW.size or len(raw) != HEADER.size + complete * stride):
        raise ValueError("Invalid SPC1 header")
    # Parameters 3 and 4 identify the earlier scout on the DFS1 ID.
    test_id = 4016 if argument in (3, 4) else 4019
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (test_id, 0, argument):
        raise ValueError("Incorrect SPC1 mailbox selection")
    code, hot, uncached, dmem, imem, destination, sp, status, vi, ri, _, seed, words, elapsed = setup
    rows = []
    single_count = min(complete, 2 * cells)
    for i in range(single_count):
        r = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, path, phase, arm, errors, clocks, stored, guard, row_sp, row_status = r[:10]
        reverse = bool(i >= cells) != (argument in (2, 4))
        cell = cells - 1 - i % cells if reverse else i % cells
        prefix, probe_index = divmod(cell % arms, len(probes))
        expected_arm = prefix * len(FULL_PROBES) + probes[probe_index]
        if (visit, path, phase, arm) != (i // cells, 2 + cell // (6 * arms), cell // arms % 6, expected_arm):
            raise ValueError(f"Unexpected SPC1 row {i}")
        prefix, probe = divmod(arm, 11)
        kind = "count" if probe > 5 else "clock" if probe else "sham"
        before, after = reference(r[10:17]), reference(r[17:24])
        opened, closed = r[24:27], r[27:30]
        lead_count = r[30] if prefix >= 2 else None
        late, early = r[34:36] if kind == "count" else (None, None)
        tick = r[34] if kind == "clock" else None
        reference_delta = (after["value"] - before["value"]) & CLOCK_MASK
        residual = 3 * reference_delta - 2 * exact(before["open"], 2, after["open"], 2)
        projection = (3 * ((tick - before["value"]) & CLOCK_MASK)
                      - 2 * exact(before["open"], 2, opened, 2)) if tick is not None else None
        rows.append(dict(visit=visit, path=("dmem", "imem")[path - 2], phase=phase, flags=errors,
                         store=bool(prefix & 1), lead=prefix >= 2, probe=kind,
                         position=(probe - 1) % 5 + 1 if probe else 0,
                         clocks=clocks, stored=stored, guard=guard, sp=row_sp, status=row_status,
                         open=opened, close=closed, bank=r[36:38], ri=r[38:40],
                         marker=r[40], done=r[41], references=[before, after], reference_residual=residual,
                         lead_count=lead_count, clock=tick, projection_half_clocks=projection,
                         early=early, late=late,
                         early_count=(early - opened[2]) & COUNT_MASK if early is not None else None,
                         late_count=(late - opened[2]) & COUNT_MASK if late is not None else None))
    controls = {(r["visit"], r["path"], r["phase"], r["lead"], r["store"], r["probe"], r["position"]): r
                for r in rows}
    for key, row in controls.items():
        if (sham := controls.get((*key[:5], "sham", 0))) is not None:
            row["added_clocks"] = row["clocks"] - sham["clocks"]
        if row["store"] and (alu := controls.get((*key[:4], False, *key[5:]))) is not None:
            row["store_added_clocks"] = row["clocks"] - alu["clocks"]
            for field in ("projection_half_clocks", "early_count", "late_count"):
                if row[field] is not None:
                    row[f"store_shift_{field}"] = row[field] - alu[field]
    result = dict(sha256=hashlib.sha256(raw).hexdigest(), argument=argument, expected=planned,
                  complete=complete, flags=flags, origin=origin, code=code,
                  entries=[hot, uncached, dmem, imem], destination=destination,
                  sp=sp, status=status, vi=vi, ri=ri, seed=seed, body_words=words,
                  elapsed_count=elapsed, rows=rows)
    if paired_default:
        result["paired_rows"] = pair_rows(raw[HEADER.size + single_count * stride:], origin, False, pair_slots)
    return result


def decode_pairs(raw, mailbox):
    magic, version, argument, planned, complete, flags, stride, origin, *setup = HEADER.unpack_from(raw)
    pair_slots = GAP_SLOTS if version == 4 else PAIR_SLOTS
    arms = 2 * len(pair_slots)
    cells = 6 * arms
    if (magic != b"SPC1" or version not in (2, 4) or argument not in (3, 4) or planned != 2 * cells
            or complete > planned or stride != ROW.size or len(raw) != HEADER.size + complete * stride):
        raise ValueError("Invalid SPC1 paired CLOCK header")
    if mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4019, 0, argument):
        raise ValueError("Incorrect SPC1 paired CLOCK mailbox selection")
    code, hot, uncached, dmem, imem, destination, sp, status, vi, ri, _, seed, words, elapsed = setup
    rows = pair_rows(raw[HEADER.size:], origin, argument == 4, pair_slots)
    return dict(sha256=hashlib.sha256(raw).hexdigest(), version=version, argument=argument, expected=planned,
                complete=complete, flags=flags, origin=origin, code=code,
                entries=[hot, uncached, dmem, imem], destination=destination, sp=sp, status=status, vi=vi, ri=ri,
                seed=seed, body_words=words, elapsed_count=elapsed, rows=rows)


def pair_rows(raw, origin, reverse_first, pair_slots=PAIR_SLOTS):
    arms = 2 * len(pair_slots)
    cells = 6 * arms
    rows = []
    for index, r in enumerate(ROW.iter_unpack(raw)):
        visit, cell = divmod(index, cells)
        if bool(visit) != reverse_first:
            cell = cells - 1 - cell
        phase, arm = divmod(cell, arms)
        if r[:4] != (visit, 3, phase, arm):
            raise ValueError(f"Unexpected SPC1 paired CLOCK row {index}")
        prefix, case = divmod(arm, len(pair_slots))
        slots = tuple(s for s in pair_slots[case] if s)
        before, after = reference(r[10:17]), reference(r[17:24])
        opened, closed = r[24:27], r[27:30]
        to_open = 2 * exact(before["open"], 2, opened, 2)
        projections = tuple(3 * ((tick - before["value"]) & CLOCK_MASK) - to_open for tick in r[34:34 + len(slots)])
        rows.append(dict(visit=visit, phase=phase, case=case, store=bool(prefix), positions=slots,
                         intervening_count=case >= COUNT_SHAM,
                         flags=r[4], clocks=r[5], stored=r[6], guard=r[7], sp=r[8], status=r[9],
                         open=opened, close=closed, halves=(half(opened), half(closed)),
                         realized_phase=(2 * (((opened[2] - origin) & COUNT_MASK) % 3) + half(opened)) % 6,
                         bank=r[36:38], ri=r[38:40], bank_age=(opened[2] - r[37]) & COUNT_MASK,
                         marker=r[40], done=r[41], references=(before, after),
                         clock=r[34:34 + len(slots)], projections=projections,
                         separation=(projections[1] - projections[0]) if len(slots) == 2 else None))

    controls = {(r["visit"], r["phase"], r["store"], r["intervening_count"], r["positions"]): r
                for r in rows}
    for (visit, phase, store, count, positions), row in controls.items():
        sham = controls.get((visit, phase, store, count, ()))
        if sham:
            row["added_clocks"] = row["clocks"] - sham["clocks"]
        if store and (alu := controls.get((visit, phase, False, count, positions))):
            row["store_added_clocks"] = row["clocks"] - alu["clocks"]
            row["store_shift"] = tuple(a - b for a, b in zip(row["projections"], alu["projections"], strict=True))
        if len(positions) != 2 or not sham:
            continue
        first, second = (controls.get((visit, phase, store, count, (slot,))) for slot in positions)
        if first and second:
            first_cost = first["clocks"] - sham["clocks"]
            row["first_minus_single"] = row["projections"][0] - first["projections"][0]
            row["second_minus_single"] = row["projections"][1] - second["projections"][0]
            row["second_residual"] = row["second_minus_single"] - 2 * first_cost
            row["duration_residual"] = row["clocks"] - first["clocks"] - second["clocks"] + sham["clocks"]
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="Require every visit and a passing guest grade")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    result = decode(args.raw.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print(f"SPC1 {result['complete']}/{result['expected']} visits, guest flags {result['flags']:#04x}")
    if args.check and (result["complete"] != result["expected"] or result["flags"]
                       or any(row["flags"] for row in (*result["rows"], *result.get("paired_rows", ())))):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
