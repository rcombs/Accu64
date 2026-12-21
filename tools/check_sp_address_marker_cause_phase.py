#!/usr/bin/env python3
"""Decode SMC1 Cause grids, phase intersections and signed address/marker contrasts."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import ROW, count_delta, decode_visit
    from .check_sp_word_cause_grid import HEADER, PHASE_DELAY, PLAN
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import ROW, count_delta, decode_visit
    from check_sp_word_cause_grid import HEADER, PHASE_DELAY, PLAN
    from scope_mailbox import decode as decode_mailbox

ID = 2496
SPACING = (0, 1, 4, 269)
PHASE_ROWS = 4 * len(SPACING)
PRIMARY = len(PHASE_DELAY) * PHASE_ROWS
DEFAULT = PRIMARY + 2 * PHASE_ROWS


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "SMC1"):
            raise ValueError("expected an SMC1 mailbox")
    (magic, version, profile, count, expected, stride, errors, period, source, destination, early_pc,
     offer_pc, marker_pc, end_pc, code, release_pc, cause_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    if (magic != b"SMC1" or version != 1 or profile not in (0, 1, 2)
            or len(raw) != HEADER.size + count * stride or stride != PLAN.size + ROW.size
            or count > expected or expected != (2 * PRIMARY if profile else DEFAULT)
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SMC1 header")
    if (period, source, destination, early_pc, offer_pc, marker_pc, end_pc) != (
            2979, 0x1E0000, 0x380, 0x14, 0x44C, 0x450, 0x55C):
        raise ValueError("unexpected fixed SP worker addresses")
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        phase, delay, lane, positive_open = PLAN.unpack_from(raw, start)
        words = ROW.unpack_from(raw, start + PLAN.size)
        arm, bank, offset = words[:3]
        cell = expected - index - 1 if profile == 2 else index
        want_lane = cell // PRIMARY
        grid = cell // PHASE_ROWS % 8
        want_phase = 1 + 4 * grid if want_lane and not profile else grid
        want_arm = cell % PHASE_ROWS // 2
        if (phase, delay, lane, arm, bank, offset) != (
                want_phase, PHASE_DELAY[want_phase], want_lane, want_arm,
                (cell ^ want_phase ^ want_arm ^ want_lane) & 1, -160):
            raise ValueError(f"unexpected SMC1 visit order at row {index}")
        active = not arm & 1
        row = decode_visit(words, "read" if active else "nop")
        event = row["irq_from_release"]
        row.update(
            phase=phase, delay=delay, marker_slot=lane, active=active,
            spacing=SPACING[arm // 2], dram_pc=offer_pc - 4 * (SPACING[arm // 2] + 1),
            marker_pc=marker_pc + 4 * lane, positive_open=positive_open,
            last_negative=[event[0], event[0] + 1] if event else None,
            first_positive=[count_delta(positive_open, row["release"][0]), event[1]] if event else None,
            poll_count_residue=event[1] % 4 if event else None,
        )
        rows.append(row)
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), profile=profile, count=count,
                expected=expected, errors=errors, period=period, code=code, release_pc=release_pc,
                source=source, destination=destination, offer_pc=offer_pc, cause_pc=cause_pc,
                initial_ri=initial_ri, final_ri=final_ri, vi_before=video[:14], vi_after=video[14:], rows=rows)


def intersection(windows):
    lo, hi = max(w[0] for w in windows), min(w[1] for w in windows)
    return [lo, hi] if lo <= hi else None


def analyses(packet):
    groups = defaultdict(list)
    by_cell = {}
    for row in packet["rows"]:
        if row["errors"] or not row["irq_from_release"]:
            continue
        marker, bank, spacing, active, phase = (
            row[k] for k in ("marker_slot", "bank", "spacing", "active", "phase"))
        groups[marker, bank, spacing, active].append(row["irq_from_release"])
        by_cell[marker, bank, spacing, active, phase] = row
    intersections = [
        dict(marker_slot=m, bank=b, spacing=s, active=a, phases=len(windows),
             window=intersection(windows), individual=windows)
        for (m, b, s, a), windows in sorted(groups.items())
    ]
    pairs = []
    for (m, b, s, a, phase), row in by_cell.items():
        controls = {}
        if s:
            controls["spacing_minus_adjacent"] = by_cell.get((m, b, 0, a, phase))
        if a:
            controls["active_minus_nop"] = by_cell.get((m, b, s, False, phase))
        if m:
            controls["marker_next_minus_primary"] = by_cell.get((0, b, s, a, phase))
        for kind, control in controls.items():
            if control is None:
                continue
            left, right = row["irq_from_release"], control["irq_from_release"]
            pairs.append(dict(
                marker_slot=m, bank=b, spacing=s, active=a, phase=phase, kind=kind,
                release_residue_match=row["poll_count_residue"] == control["poll_count_residue"],
                edge_aperture=intersection([row["edge_from_release"], control["edge_from_release"]]),
                left=left, right=right, close_delta=left[1] - right[1],
                signed_interval=[left[0] - right[1], left[1] - right[0]],
            ))
    return intersections, pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    intersections, pairs = analyses(packet)
    print(f"{packet['count']}/{packet['expected']} SMC1 visits, guest flags {packet['errors']:#x}")
    for entry in intersections:
        print("intersection", {k: v for k, v in entry.items() if k != "individual"})
    deltas = defaultdict(Counter)
    for p in pairs:
        key = (p["kind"], p["marker_slot"], p["spacing"], p["active"])
        deltas[key][p["close_delta"]] += 1
    for key, bins in sorted(deltas.items()):
        print(*key, sorted(bins.items()))
    for row in packet["rows"]:
        if row["errors"]:
            print("First flagged visit", row)
            break
    if args.json:
        args.json.write_text(json.dumps(packet | {"intersections": intersections, "pairs": pairs}, indent=2) + "\n")
    return int(bool(packet["errors"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
