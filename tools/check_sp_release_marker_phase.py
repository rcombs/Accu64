#!/usr/bin/env python3
"""Decode SMP1 and SMF1 isolated RSP interrupt and MI observations."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
from check_sp_word_offer_phase import EXTRA, PRECISE_SHARED_ORIGIN, precise_clocks

FOOTER = Struct(">II")
DESCRIPTOR = {1: Struct(">4I"), 2: Struct(">6I")}
PHASES = PADS = MI_ARMS = 6
CAUSE_ARMS = BANKS = 2
ARMS = CAUSE_ARMS + MI_ARMS
ACTIVE = PHASES * PADS * BANKS * ARMS
TOTAL = ACTIVE + PHASES * BANKS * 3
FINE_PADS, FINE_MI_ARMS = 4, 9
FIXED_STRIDE = ROW.size + EXTRA.size + PRECISE_SHARED_ORIGIN.size


def decode(raw):
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     _, _, marker_pc, break_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    fine = magic == b"SMF1"
    falling = fine and profile >= 9
    pads = FINE_PADS if fine else PADS
    arms = CAUSE_ARMS + FINE_MI_ARMS if fine else ARMS
    active_rows = PHASES * pads * BANKS * arms
    total = active_rows if fine else TOTAL
    descriptor = DESCRIPTOR[2] if fine else DESCRIPTOR.get(version)
    if (descriptor is None or (fine and (version != 1 or profile not in (7, 8, 9, 10)))
            or (not fine and (magic != b"SMP1" or profile not in (5, 6)))
            or not 0 <= count <= expected == total or stride != FIXED_STRIDE + descriptor.size
            or len(raw) != HEADER.size + count * stride + FOOTER.size):
        raise ValueError("invalid SP marker packet")
    idle_mi, origin = FOOTER.unpack_from(raw, len(raw) - FOOTER.size)
    rows = []
    for i in range(count):
        offset = HEADER.size + i * stride
        words = ROW.unpack_from(raw, offset)
        offset += ROW.size
        pad, marker_slot = EXTRA.unpack_from(raw, offset)
        offset += EXTRA.size
        proof = PRECISE_SHARED_ORIGIN.unpack_from(raw, offset)
        offset += PRECISE_SHARED_ORIGIN.size
        target, marker, rd, wr, *cursor = descriptor.unpack_from(raw, offset)
        cell = i if profile & 1 else total - 1 - i
        active = cell < active_rows
        group, arm = divmod(cell, arms) if active else divmod(cell - active_rows, 3)
        phase = group // (pads * BANKS) if active else group // BANKS
        if ((words[0], words[1], words[2], proof[0], pad, marker_slot) !=
                (arm, group % BANKS, 8, phase, group // BANKS % pads if active else 0, marker_pc // 4 + pad)
                or marker != ((2 if falling else 1) if active else 0)):
            raise ValueError(f"invalid SP marker visit {i}")
        row = decode_visit(words, f"cause-{arm}" if arm < CAUSE_ARMS else f"mi-{arm - CAUSE_ARMS}")
        row["pad"] = pad
        clocks = (origin, *proof)
        if falling and arm < CAUSE_ARMS:
            # The clock reconstruction expects a first low-to-high sample.
            # Keep the original falling-edge Cause words in the packet.
            clocks = (*clocks[:10], *(cause ^ 0x400 for cause in proof[9:]))
        row.update(precise_clocks(row, clocks))
        row.pop("offer_from_edge_qcount", None)
        row.pop("probe_from_edge_qcount", None)
        row["cause_valid"] = row.pop("precise_valid") if active and arm < CAUSE_ARMS else None
        row.pop("precise_valid", None)
        row.update(index=i, active=active, marker=marker, marker_nops=pad, marker_slot=marker_slot,
                   target_cpu=target, original_lengths=(rd, wr), original_cursor=cursor or None)
        if falling and arm < CAUSE_ARMS:
            row["cause_samples"] = proof[9:]
        if not active or arm >= CAUSE_ARMS or falling:
            row.update(irq_from_edge=None, irq_from_release=None)
        if arm >= CAUSE_ARMS:
            row.pop("cause_samples", None)
            raw_mi, close_a, close_b, close_c = proof[9:13]
            train = proof[6:9]
            issue = count_clock(row, train[2], train[1], train[0]) + 2
            returned = count_clock(row, close_a, close_b, close_a)
            row.update(mi_read=raw_mi, mi_asserted=bool(raw_mi & 1), mi_open=train,
                       mi_changed=bool(raw_mi & 1) != falling, late_cause=row["cause"],
                       mi_return=(close_a, close_b, close_c), mi_from_issue_qcount=(issue, returned))
        rows.append(row)
    return dict(profile=profile, version=version, count=count, expected=expected, errors=errors, period=period,
                source=source, destination=destination, marker_pc=marker_pc, terminal_pc=break_pc,
                code=code, release_pc=release_pc, initial_ri=initial_ri, final_ri=final_ri,
                vi_before=video[:14], vi_after=video[14:], idle_mi=idle_mi, origin=origin, rows=rows)


def count_clock(row, count, half_upper, half_lower):
    half = count_delta(half_upper, half_lower) - 1
    return 4 * count_delta(count, row["release"][0]) + 2 * half - 2 * (1 + row["release_half"])


def groups(packet):
    rows = defaultdict(list)
    for r in packet["rows"]:
        if r["active"]:
            rows[(r["actual_phase"], r["marker_nops"], r["bank"])].append(r)
    result = []
    for key, records in sorted(rows.items()):
        cause = [r["marker_from_issue_qcount"] for r in records
                 if r["arm"].startswith("cause") and "marker_from_issue_qcount" in r]
        before = [r["mi_from_issue_qcount"][0] for r in records
                  if "mi_changed" in r and not r["mi_changed"]]
        after = [r["mi_from_issue_qcount"][1] for r in records if r.get("mi_changed")]
        mi_rows = sorted((r for r in records if "mi_changed" in r), key=lambda r: r["mi_from_issue_qcount"][0])
        result.append(dict(
            phase=key[0], nops=key[1], bank=key[2], cause_brackets=cause,
            cause_intersection=[max(lo for lo, _ in cause), min(hi for _, hi in cause)] if len(cause) == 2 else None,
            mi_bracket=[max(before), min(after)] if before and after else None,
            mi_samples=[(r["mi_from_issue_qcount"], r["mi_read"]) for r in mi_rows],
            last_old_issue=max(before) if before else None,
            first_new_issue=min((r["mi_from_issue_qcount"][0] for r in mi_rows if r["mi_changed"]), default=None),
        ))
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packets", nargs="+", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    packets = [decode(path.read_bytes()) for path in args.packets]
    for path, packet in zip(args.packets, packets, strict=True):
        packet["groups"] = groups(packet)
        packet["path"] = str(path)
        print(f"{path} {packet['count']}/{packet['expected']} visits flags {packet['errors']:#x}")
        print("visit flags", dict(Counter(r["errors"] for r in packet["rows"])))
        for group in packet["groups"]:
            print(group["phase"], group["nops"], group["bank"],
                  group["cause_intersection"], group["mi_bracket"],
                  group["last_old_issue"], group["first_new_issue"])
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(any(p["errors"] or p["count"] != p["expected"] for p in packets))


if __name__ == "__main__":
    raise SystemExit(main())
