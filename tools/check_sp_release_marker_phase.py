#!/usr/bin/env python3
"""Decode the isolated RSP marker and independent Cause and MI observations."""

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
FIXED_STRIDE = ROW.size + EXTRA.size + PRECISE_SHARED_ORIGIN.size


def decode(raw):
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     _, _, marker_pc, break_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    if (magic != b"SMP1" or version not in DESCRIPTOR or profile not in (5, 6)
            or not 0 <= count <= expected == TOTAL or stride != FIXED_STRIDE + DESCRIPTOR[version].size
            or len(raw) != HEADER.size + count * stride + FOOTER.size):
        raise ValueError("invalid SMP1 packet")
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
        target, active, rd, wr, *cursor = DESCRIPTOR[version].unpack_from(raw, offset)
        cell = count_index(profile, i)
        group, arm = divmod(cell, ARMS) if cell < ACTIVE else divmod(cell - ACTIVE, 3)
        phase = group // (PADS * BANKS) if active else group // BANKS
        if ((words[0], words[1], words[2], proof[0], pad, marker_slot) !=
                (arm, group % BANKS, 8, phase, group // BANKS % PADS if active else 0, marker_pc // 4 + pad)
                or active != (cell < ACTIVE)):
            raise ValueError(f"invalid SMP1 visit {i}")
        row = decode_visit(words, f"cause-{arm}" if arm < CAUSE_ARMS else f"mi-{arm - CAUSE_ARMS}")
        row["pad"] = pad
        row.update(precise_clocks(row, (origin, *proof)))
        row.pop("offer_from_edge_qcount", None)
        row.pop("probe_from_edge_qcount", None)
        row["cause_valid"] = row.pop("precise_valid") if active and arm < CAUSE_ARMS else None
        row.pop("precise_valid", None)
        row.update(index=i, active=bool(active), marker_nops=pad, marker_slot=marker_slot,
                   target_cpu=target, original_lengths=(rd, wr), original_cursor=cursor or None)
        if not active or arm >= CAUSE_ARMS:
            row.update(irq_from_edge=None, irq_from_release=None)
        if arm >= CAUSE_ARMS:
            row.pop("cause_samples", None)
            raw_mi, close_a, close_b, close_c = proof[9:13]
            train = proof[6:9]
            issue = count_clock(row, train[2], train[1], train[0]) + 2
            returned = count_clock(row, close_a, close_b, close_a)
            row.update(mi_read=raw_mi, mi_asserted=bool(raw_mi & 1), mi_open=train,
                       mi_return=(close_a, close_b, close_c), mi_from_issue_qcount=(issue, returned))
        rows.append(row)
    return dict(profile=profile, version=version, count=count, expected=expected, errors=errors, period=period,
                source=source, destination=destination, marker_pc=marker_pc, terminal_pc=break_pc,
                code=code, release_pc=release_pc, initial_ri=initial_ri, final_ri=final_ri,
                vi_before=video[:14], vi_after=video[14:], idle_mi=idle_mi, origin=origin, rows=rows)


def count_index(profile, index):
    return TOTAL - 1 - index if profile == 6 else index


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
                  if "mi_asserted" in r and not r["mi_asserted"]]
        after = [r["mi_from_issue_qcount"][1] for r in records if r.get("mi_asserted")]
        result.append(dict(
            phase=key[0], nops=key[1], bank=key[2], cause_brackets=cause,
            cause_intersection=[max(lo for lo, _ in cause), min(hi for _, hi in cause)] if len(cause) == 2 else None,
            mi_bracket=[max(before), min(after)] if before and after else None,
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
                  group["cause_intersection"], group["mi_bracket"])
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(any(p["errors"] or p["count"] != p["expected"] for p in packets))


if __name__ == "__main__":
    raise SystemExit(main())
