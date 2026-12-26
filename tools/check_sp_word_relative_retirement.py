#!/usr/bin/env python3
"""Decode fixed-slot SP length, destination and BUSY samples from SWR1."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import GUARD, HEADER, ROW, TAG, count_delta, decode_visit
    from .check_sp_word_bank_service import difference, intersect
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import GUARD, HEADER, ROW, TAG, count_delta, decode_visit
    from check_sp_word_bank_service import difference, intersect
    from scope_mailbox import decode as decode_mailbox

SOURCES = (0x1E0000, 0x3E0000)
OFFSETS = (-160, 8, 12)
SLOTS = (0, 4, 8, 12, 16, 20, 28, 32, 36, 40, 44, 48, 52, 56, 60)
KINDS = ("len", "word", "busy")
NEW = {"len": 0xFF8, "word": TAG, "busy": 0}
OLD = {"len": 0, "word": GUARD, "busy": 1}
SAMPLES = struct.Struct(">8I")
STRIDE = 4 + ROW.size + SAMPLES.size
FULL_ARMS = 33 + len(SLOTS) * len(KINDS)
WORD_SLOTS = ((48, 52), (40, 44))
LATE_ARMS = 3
LATE_VISITS = 2 * len(SOURCES) * 2 * LATE_ARMS


def arm_name(arm, source):
    if arm >= FULL_ARMS:
        return f"word-{WORD_SLOTS[SOURCES.index(source)][arm - FULL_ARMS]}"
    if arm < 4:
        return f"{'word' if arm & 2 else 'busy'}-split-{arm & 1}"
    if arm < 6:
        return ("untapped", "dry")[arm - 4]
    if arm < 9:
        return f"{KINDS[arm - 6]}-24"
    if arm < 33:
        index = arm - 9
        return f"{'word' if index & 2 else 'busy'}-pair-{index // 4}-{index & 1}"
    index, kind = divmod(arm - 33, len(KINDS))
    return f"{KINDS[kind]}-{SLOTS[index]}"


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2844, 0, "SWR1"):
            raise ValueError("expected an SWR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated SWR1 header")
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri,
     *video) = HEADER.unpack_from(raw)
    arms = FULL_ARMS if profile else 13
    sweep = 4 * len(OFFSETS) * arms
    added = LATE_VISITS if version == 5 else 8 if version == 4 and not profile else 0
    if (magic != b"SWR1" or version not in (2, 3, 4, 5) or profile > 2 or count > expected
            or stride != STRIDE or expected != sweep + added
            or len(raw) != HEADER.size + count * stride + (4 if version >= 3 else 0)
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SWR1 header")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, SOURCES[0], 0x380, 0x448, 0x44C, 0x450, 0x56C):
        raise ValueError("unexpected SWR1 worker")
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        source = int.from_bytes(raw[start:start + 4], "big")
        words = ROW.unpack_from(raw, start + 4)
        phase = None
        if version == 5 and index >= sweep:
            cell = index - sweep if profile != 2 else expected - index - 1
            phase, group = cell // (4 * LATE_ARMS), 1
            arm = FULL_ARMS + cell // 4 % LATE_ARMS
        else:
            cell = sweep - index - 1 if profile == 2 else index
            group, arm = cell // (4 * arms), cell // 4 % arms
            if cell >= sweep:
                group, arm = 1, FULL_ARMS + (cell - sweep) // 4
        if (source, *words[:3]) != (
                SOURCES[((cell // 2) ^ arm) & 1], arm, (cell ^ group ^ arm) & 1, OFFSETS[group]):
            raise ValueError(f"unexpected visit order at row {index}")
        name = arm_name(arm, source) if phase is None else ("untapped", "word-before", "word-after")[arm - FULL_ARMS]
        row = decode_visit(words, name)
        row["source"] = source
        lo, hi = row["edge_from_release"]
        release_lo, release_hi = row["release"]
        row["release_from_edge"] = [-hi, count_delta(release_hi, release_lo) - lo]
        packed_slots, n, primary, secondary, *values = SAMPLES.unpack_from(raw, start + 4 + ROW.size)
        if n > len(values) or primary >= len(KINDS) or secondary >= len(KINDS):
            raise ValueError(f"invalid SWR1 samples at row {index}")
        slots = [(packed_slots >> (8 * i)) & 0xFF for i in range(n)]
        if slots != sorted(set(slots)) or any(slot >= 64 for slot in slots):
            raise ValueError(f"invalid SWR1 slots at row {index}")
        row["samples"] = [
            dict(kind=KINDS[secondary if (i >= 2 if arm < 4 else i & 1) else primary],
                 slot=slot, pc=sample_pc + 4 * slot, value=value)
            for i, (slot, value) in enumerate(zip(slots, values))
        ]
        if phase is not None:
            if phase != secondary:
                raise ValueError(f"unexpected release selection at row {index}")
            row["release_class"] = 2 + phase
            row["actual_release_delay"] = count_delta(release_lo, row["gate"])
        rows.append(row)
    idle_mi = int.from_bytes(raw[-4:], "big") if version >= 3 else None
    return dict(mailbox=mailbox, version=version, idle_mi=idle_mi,
                profile=profile, expected=expected, count=count, errors=errors,
                period=period, code=code, release_pc=release_pc, dram_pc=dram_pc, offer_pc=offer_pc,
                initial_ri=initial_ri, final_ri=final_ri, vi_before=video[:14], vi_after=video[14:], rows=rows)


def edge(samples, kind):
    """Return (last old, first new] in program slots, with clipped endpoints."""
    old = [s["slot"] for s in samples if s["kind"] == kind and s["value"] == OLD[kind]]
    new = [s["slot"] for s in samples if s["kind"] == kind and s["value"] == NEW[kind]]
    return [max(old, default=None), min(new, default=None)]


def transitions(packet):
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if "release_class" not in row:
            cohorts[row["offset"], row["source"], row["bank"]][row["arm"]] = row

    results = []
    for (offset, source, bank), rows in sorted(cohorts.items()):
        reference = rows.get("untapped")
        singles = [row for row in rows.values() if len(row["samples"]) == 1]
        pairs = {}
        for name, row in rows.items():
            if "-pair-" not in name and "-split-" not in name:
                continue
            peer = name.split("-")[0]
            length, other = [edge(row["samples"], kind) for kind in ("len", peer)]
            slots = {s["slot"]: s for s in row["samples"]}
            disagreements = []
            for control in singles:
                sample = control["samples"][0]
                observed = slots.get(sample["slot"])
                if (observed and observed["kind"] == sample["kind"] and observed["value"] != sample["value"]
                        and intersect(row["release_from_edge"], control["release_from_edge"])):
                    disagreements.append(dict(slot=sample["slot"], kind=sample["kind"],
                                              paired=observed["value"], isolated=sample["value"]))
            pairs[name] = dict(
                length=length, peer=other,
                peer_minus_length=(difference(other, length) if None not in length + other else None),
                marker_minus_untapped=(difference(row["irq_from_release"], reference["irq_from_release"])
                                       if reference and row["irq_from_release"] and reference["irq_from_release"]
                                       and intersect(row["release_from_edge"], reference["release_from_edge"]) else None),
                disagreements=disagreements,
            )
        matched_pairs = {}
        for peer in ("busy", "word"):
            aligned = [rows[name] for name in pairs if name.startswith(f"{peer}-pair-")
                       and pairs[name]["marker_minus_untapped"] is not None]
            samples = [sample for row in aligned for sample in row["samples"]]
            cuts = {kind: edge(samples, kind) for kind in ("len", peer)}
            conflicts = [kind for kind, (lo, hi) in cuts.items()
                         if lo is not None and hi is not None and lo >= hi]
            matched_pairs[peer] = dict(cuts=cuts, conflicts=conflicts)
        results.append(dict(offset=offset, source=source, bank=bank, pairs=pairs,
                            matched_pairs=matched_pairs,
                            isolated={kind: edge([row["samples"][0] for row in singles], kind) for kind in KINDS}))
    return results


def word_cohorts(packet):
    cohorts = defaultdict(dict)
    for row in packet["rows"]:
        if "release_class" in row:
            cohorts[row["source"], row["bank"], row["release_class"]][row["arm"]] = row
    return [dict(source=source, bank=bank, release_class=phase,
                 rows=[rows[k] for k in ("untapped", "word-before", "word-after") if k in rows])
            for (source, bank, phase), rows in sorted(cohorts.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    records = transitions(packet)
    words = word_cohorts(packet)
    print(f"{packet['count']}/{packet['expected']} visits, errors {packet['errors']:#x}")
    if packet["idle_mi"] is not None:
        print(f"Idle raw MI {packet['idle_mi']:#x}")
    for record in records:
        print(f"{record['offset']:+4d} {record['source']:#08x} BANK {record['bank']}: "
              f"isolated {record['isolated']}")
        for name, pair in sorted(record["pairs"].items()):
            print(f"  {name}: len {pair['length']} peer {pair['peer']} "
                  f"delta {pair['peer_minus_length']} marker {pair['marker_minus_untapped']} "
                  f"mismatches {len(pair['disagreements'])}")
        print(f"  paired cohorts: {record['matched_pairs']}")
    for cohort in words:
        print(f"  {cohort['source']:#08x} BANK {cohort['bank']} gate +{cohort['release_class']}: "
              f"{[sample for row in cohort['rows'] for sample in row['samples']]}")
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, transitions=records, late_words=words),
                                        indent=2) + "\n")
    return int(packet["errors"] != 0 or packet["count"] != packet["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
