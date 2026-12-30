#!/usr/bin/env python3
"""Decode SOP1 and SOP2 isolated SP reads against release and BANK phase."""

import argparse
from collections import defaultdict
from itertools import combinations
import json
from pathlib import Path
from struct import Struct

try:
    from .check_sp_bank_eligibility import GUARD, HEADER, ROW, TAG, count_delta, decode_visit
    from .check_sp_word_bank_service import difference, intersect
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import GUARD, HEADER, ROW, TAG, count_delta, decode_visit
    from check_sp_word_bank_service import difference, intersect
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


ID = 2856
RELEASES = (8, 10, 12)
FULL_PADS = range(19)
COMPACT_PADS = (0, 6, 12, 18)
ARMS = ("marker", "dry", "len-8", "len-20", "len-24", "len-32", "len-16", "busy-24", "word-24")
SLOTS = (None, None, 8, 20, 24, 32, 16, 24, 24)
MARKER_SLOT = 64
EXTRA = Struct(">II")
IDLE = Struct(">I")
PRECISE_CLOCK = Struct(">22I")
PRECISE_SHARED_ORIGIN = Struct(">21I")
PRECISE_TRIALS = ((8, 0), (8, 1), (8, 2), (8, 3), (10, 0), (10, 1))
PRECISE_ARMS = ("marker", "dry", "len-16", "len-20", "len-22", "len-23", "len-24", "len-25", "len-28", "busy-24")
PRECISE_SLOTS = (None, None, 16, 20, 22, 23, 24, 25, 28, 24)
FIXED_TRIALS = ((5, 0), (8, 0), (11, 0), (10, 1))
FIXED_ARMS = (("marker", 0, None), ("dry", 1, None), ("len-12", 9, 12), ("len-22", 12, 22),
              ("len-23", 10, 23), ("len-24", 4, 24), ("len-25", 11, 25), ("len-32", 5, 32))
FIXED_COMPACT_TRIALS = (FIXED_TRIALS[0], FIXED_TRIALS[1], FIXED_TRIALS[3])
FIXED_COMPACT_ARMS = tuple(tuple(FIXED_ARMS[i] for i in indices)
                           for indices in ((0, 1, 2, 4, 7), (0, 1, 2, 5, 6), (0, 1, 2, 3, 5)))
PHASES = 6


def precise_clocks(row, proof, coarse=False):
    origin, phase, bank_check, op0, op1, cl1, cl2, tr0, tr1, end, *cause = proof
    release, close = row["release"]
    bank_hi = row["pre"][-1][1]
    bank_half = count_delta(bank_check, bank_hi) - 3
    half = count_delta(op1, op0) - 1
    close_half = count_delta(cl1, close) - 1
    if coarse:
        irq = row["irq_from_release"]
        irq_open, irq_close = irq or (0, 0)
        train_half = count_delta(tr0, (release + irq_close) & 0xffffffff) - 2
    else:
        train_half = count_delta(tr1, tr0) - 1
    actual = (2 * (((release - origin) & 0xffffffff) % 3) + half + 1) % PHASES
    advance = 2 * (count_delta(release, row["gate"]) - 2) + half - bank_half
    positive = [i for i, value in enumerate(cause) if value & 0x400]
    first = positive[0] if positive else None
    marker_valid = (irq is not None and irq_close - irq_open == 5 and irq_close % 4 == 1
                    if coarse else count_delta(end, tr0) == 14 and first is not None and first > 0
                    and positive == list(range(first, len(cause))))
    valid = (all(h in (0, 1) for h in (bank_half, half, close_half, train_half))
             and count_delta(release, op0) == 4 and count_delta(cl2, close) == 3
             and 2 * count_delta(close, release) + close_half - half > 0
             and actual == phase and 0 <= advance < PHASES and marker_valid)
    lo, hi = row["edge_from_release"]
    issue = 2 * (half + 1)
    result = dict(origin=origin, phase=phase, actual_phase=actual, bank_half=bank_half, release_half=half,
                  close_half=close_half, advance_cpu=advance, bank_check=bank_check,
                  release_from_bank_read_cpu=2 * count_delta(release, bank_hi) + half + 1 - bank_half,
                  release_stamps=(op0, op1, release, close, cl1, cl2),
                  train=(tr0, tr1, end), cause_samples=cause, precise_valid=valid,
                  exact_release_from_edge_qcount=[issue - 4 * hi, issue - 4 * lo])
    if valid:
        if coarse:
            mark = 4 * irq_close + 2 * train_half - 2
            width = 16
        else:
            mark = 2 * (count_delta(tr0, release) * 2 + train_half + 4 + 2 * first)
            width = 4
        result["marker_from_issue_qcount"] = [mark - issue - width, mark - issue]
        marker_from_edge = [mark - width - 4 * hi, mark - 4 * lo]
        result["offer_from_edge_qcount"] = [t + 3 * (row["pad"] - MARKER_SLOT - 1) for t in marker_from_edge]
        if "slot" in row:
            result["probe_from_edge_qcount"] = [t + 3 * (row["pad"] + row["slot"] - MARKER_SLOT)
                                                for t in marker_from_edge]
    return result


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"]) != (ID, 0) or mailbox["raw_magic"] not in ("SOP1", "SOP2"):
            raise ValueError("expected an SOP1 or SOP2 mailbox")
    if len(raw) < HEADER.size + IDLE.size:
        raise ValueError("truncated SOP1 header")
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri,
     *video) = HEADER.unpack_from(raw)
    fixed = (magic, version) == (b"SOP1", 4)
    fixed_compact = fixed and profile in (0, 28)
    fixed_trials = FIXED_COMPACT_TRIALS if fixed_compact else FIXED_TRIALS
    precise = magic == b"SOP2" or fixed
    shared_origin = fixed or (magic, version) == (b"SOP2", 2)
    names = PRECISE_ARMS if precise else ARMS
    slots = PRECISE_SLOTS if precise else SLOTS
    if shared_origin and not fixed:
        names += ("len-12",)
        slots += (12,)
    clock = PRECISE_SHARED_ORIGIN if shared_origin else PRECISE_CLOCK
    footer_size = IDLE.size * (2 if shared_origin else 1)
    if fixed:
        profiles = (0, 26, 27, 28)
        arms = len(FIXED_COMPACT_ARMS[0] if fixed_compact else FIXED_ARMS)
        groups = len(fixed_trials) * PHASES * (1 if fixed_compact else 2)
    elif precise:
        profiles = (3, 4)
        arms = len(names)
        groups = len(PRECISE_TRIALS) * PHASES
    else:
        profiles = (0, 1, 2)
        arms = len(names) if profile else 7
        pads = FULL_PADS if profile else COMPACT_PADS
        groups = len(RELEASES) * len(pads)
    if ((magic, version) not in ((b"SOP2", 1), (b"SOP2", 2), (b"SOP1", 3), (b"SOP1", 4))
            or profile not in profiles or count > expected
            or stride != ROW.size + EXTRA.size + (clock.size if precise else 0)
            or expected != groups * 2 * arms
            or len(raw) != HEADER.size + count * stride + footer_size
            or (mailbox is not None and mailbox["parameter"] != profile)):
        raise ValueError("invalid SOP1 or SOP2 header")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1e0000, 0x380, 0x448, 0x44c, 0x450, 0x55c):
        raise ValueError("unexpected SP worker or refresh period")
    rows = []
    origin = IDLE.unpack_from(raw, len(raw) - IDLE.size)[0] if shared_origin else None
    for i in range(count):
        start = HEADER.size + i * stride
        words = ROW.unpack_from(raw, start)
        pad, slot = EXTRA.unpack_from(raw, start + ROW.size)
        cell = expected - 1 - i if profile in (2, 4, 27, 28) else i
        group, arm = cell // (2 * arms), cell // 2 % arms
        if fixed:
            trial = group // PHASES % len(fixed_trials)
            plan = FIXED_COMPACT_ARMS[trial] if fixed_compact else FIXED_ARMS
            name, arm_id, expected_slot = plan[arm]
            offset, expected_pad = fixed_trials[trial]
        else:
            name, arm_id, expected_slot = names[arm], arm, slots[arm]
            offset, expected_pad = PRECISE_TRIALS[group // PHASES] if precise else (
                RELEASES[group // len(pads)], pads[group % len(pads)])
        bank = (cell ^ group ^ arm) & 1
        if (*words[:3], pad) != (arm_id, bank, offset, expected_pad):
            raise ValueError(f"unexpected visit order at row {i}")
        if expected_slot != (slot if arm >= 2 else None) and not words[5]:
            raise ValueError(f"unexpected probe slot at row {i}")
        row = decode_visit(words, name)
        lo, hi = row["edge_from_release"]
        release_lo, release_hi = row["release"]
        row.update(index=i, pad=pad, release_from_edge=[-hi, count_delta(release_hi, release_lo) - lo],
                   entry_pc=-4 * pad & 0xfff, offer_release_slot=offer_pc // 4 + pad,
                   marker_slot=MARKER_SLOT - pad)
        if arm >= 2:
            row.update(slot=slot, sample_pc=sample_pc + 4 * slot)
        if row["irq_from_edge"] is not None:
            # Compare clocks without rounding. One RCP clock is three
            # quarters of Count. This projection refers to the observed
            # CPU marker and includes the unknown propagation offset.
            offer_delta = 3 * (pad - MARKER_SLOT - 1)
            cause_cut = row["irq_from_edge"]
            row["offer_from_edge_qcount"] = [4 * b + offer_delta for b in cause_cut]
            if arm >= 2:
                row["probe_from_edge_qcount"] = [4 * b + 3 * (pad + slot - MARKER_SLOT) for b in cause_cut]
        if precise:
            proof = clock.unpack_from(raw, start + ROW.size + EXTRA.size)
            if shared_origin:
                proof = (origin, *proof)
            coarse = fixed and group < len(fixed_trials) * PHASES
            row.update(precise_clocks(row, proof, coarse=coarse))
            row["precise_valid"] &= proof[1] == group % PHASES
            if fixed:
                row["observer"] = "coarse" if coarse else "dense"
        rows.append(row)
    return dict(mailbox=mailbox, precise=precise, fixed=fixed, version=version, profile=profile,
                count=count, expected=expected,
                errors=errors, period=period,
                source=source, code=code, release_pc=release_pc, dram_pc=dram_pc, offer_pc=offer_pc,
                initial_ri=initial_ri, final_ri=final_ri, vi_before=video[:14], vi_after=video[14:],
                idle_mi=IDLE.unpack_from(raw, len(raw) - footer_size)[0], rows=rows)


def valid(row):
    return not row["errors"] and row["irq_from_edge"] is not None


def release_controls(packet):
    controls = {(r["offset"], r["pad"], r["bank"]): r for r in packet["rows"] if r["arm"] == "marker"}
    result = []
    for row in packet["rows"]:
        k = row["offset"], 0 if row["arm"] == "marker" else row["pad"], row["bank"]
        if k not in controls or controls[k] is row:
            continue
        ref = controls[k]
        if not valid(row) or not valid(ref):
            continue
        overlap = intersect(row["release_from_edge"], ref["release_from_edge"])
        if overlap is not None:
            irq = row["irq_from_release"]
            base = ref["irq_from_release"]
            result.append(dict(index=row["index"], control=ref["index"], arm=row["arm"],
                               release_overlap=overlap, close_delta=irq[1] - base[1]))
    return result


def cuts(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if row["arm"].startswith("len-") and valid(row):
            groups[row["offset"], row["pad"], row["bank"]].append(row)
    result = []
    for (release, pad, bank), rows in sorted(groups.items()):
        old = max((r for r in rows if r["sample"] == 0), key=lambda r: r["slot"], default=None)
        new = min((r for r in rows if r["sample"] == 0xff8), key=lambda r: r["slot"], default=None)
        release_match = intersect(old["release_from_edge"], new["release_from_edge"]) if old and new else None
        result.append(dict(release=release, pad=pad, bank=bank,
                           last_old=old["index"] if old else None, first_new=new["index"] if new else None,
                           slots=[r["slot"] if r else None for r in (old, new)],
                           matched_release=release_match,
                           monotonic=old["slot"] < new["slot"] if old and new and release_match else None))
    return result


def runway_frontiers(packet):
    """Track last old and first new while advancing the offer at one tap distance."""
    groups = defaultdict(list)
    for row in packet["rows"]:
        if row["arm"].startswith("len-") and valid(row):
            groups[row["offset"], row["bank"], row["slot"]].append(row)
    for (release, bank, slot), rows in sorted(groups.items()):
        old = max((r for r in rows if r["sample"] == 0), key=lambda r: r["pad"], default=None)
        new = min((r for r in rows if r["sample"] == 0xff8), key=lambda r: r["pad"], default=None)
        yield dict(release=release, bank=bank, slot=slot,
                   pad_cut=[r["pad"] if r is not None else None for r in (old, new)],
                   nominal_probe_qcount=[4 * release + 3 * (r["pad"] + slot) if r is not None else None
                                         for r in (old, new)],
                   rows=[r["index"] if r is not None else None for r in (old, new)])


def matched_probes(packet):
    """Keep equal-distance taps with different release and runway ages."""
    groups = defaultdict(list)
    for row in packet["rows"]:
        if row["arm"].startswith("len-") and valid(row):
            groups[row["bank"], row["slot"]].append(row)
    for rows in groups.values():
        for a, b in combinations(sorted(rows, key=lambda r: (r["offset"], r["pad"])), 2):
            if a["offset"] == b["offset"] or a["pad"] == b["pad"]:
                continue
            nominal = 4 * (b["offset"] - a["offset"]) + 3 * (b["pad"] - a["pad"])
            if abs(nominal) > 3:
                continue
            first, second = a["probe_from_edge_qcount"], b["probe_from_edge_qcount"]
            overlap = intersect(first, second)
            if overlap is None:
                continue
            yield dict(indices=[a["index"], b["index"]], bank=a["bank"], slot=a["slot"],
                       release=[a["offset"], b["offset"]], pads=[a["pad"], b["pad"]],
                       values=[a["sample"], b["sample"]], nominal_delta_qcount=nominal,
                       probe_overlap_qcount=overlap, probe_delta_qcount=difference(second, first))


def summarize(packet):
    if packet["precise"]:
        name = "SOP1" if packet["fixed"] else "SOP2"
        print(f"{name} /{packet['profile']} {packet['count']}/{packet['expected']} visits, guest mask {packet['errors']:#x}")
        groups = defaultdict(set)
        for r in packet["rows"]:
            if "slot" in r:
                groups[r["offset"], r["pad"], r["arm"]].add(r["sample"])
        for (offset, pad, arm), values in sorted(groups.items()):
            print(offset, pad, arm, sorted(values))
        return
    rows = {(r["offset"], r["pad"], r["bank"], r["arm"]): r for r in packet["rows"]}
    print(f"{packet['count']}/{packet['expected']} visits, guest mask {packet['errors']:#x}")
    print("release pad BANK | RD_LEN slot 8/16/20/24/32 (0 = old, 1 = new) | busy/word at 24")
    display = ("len-8", "len-16", "len-20", "len-24", "len-32", "busy-24", "word-24")
    for context in sorted({key[:3] for key in rows}):
        symbols = []
        for arm in display:
            row = rows.get((*context, arm))
            if row is None or row["errors"]:
                symbols.append("-")
            elif arm == "word-24":
                symbols.append({GUARD: "0", TAG: "1"}.get(row["sample"], "?"))
            else:
                symbols.append(str(int(bool(row["sample"]))))
        print(f" {context[0]:+3}  {context[1]:3}    {context[2]}   | {' '.join(symbols[:5])} | {' '.join(symbols[5:])}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="save the raw witnesses and projected comparisons")
    parser.add_argument("--check", action="store_true", help="require a complete, error-free packet")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    summarize(packet)
    if args.json:
        if not packet["precise"]:
            packet["controls"] = release_controls(packet)
            packet["cuts"] = cuts(packet)
            packet["runway_frontiers"] = list(runway_frontiers(packet))
            packet["matched_probes"] = list(matched_probes(packet))
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check and (packet["errors"] or packet["count"] != packet["expected"]
                       or any(r["errors"] or not r.get("precise_valid", True) for r in packet["rows"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
