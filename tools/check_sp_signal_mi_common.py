#!/usr/bin/env python3
"""Decode SMI1 simultaneous RSP SIG0 and interrupt publication."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

from check_sp_bank_eligibility import HEADER, ROW, decode_visit
from check_sp_release_marker_phase import DESCRIPTOR, FIXED_STRIDE, FOOTER, count_clock
from check_sp_word_offer_phase import EXTRA, PRECISE_SHARED_ORIGIN, precise_clocks
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

FIRST, SCOUT_FIRST = 0x21, 11
PADS, BANKS, PHASES = 2, 2, 6
ARMS = (["cause"] * 2 + ["mi"] * 9 + ["status"] * 11 +
        ["mi-inert"] * 3 + ["status-inert"] * 3)
ROWS = PADS * BANKS * PHASES * len(ARMS)


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2856, 0, "SMI1"):
            raise ValueError("expected a #2856 SMI1 mailbox")
    if len(raw) < HEADER.size + FOOTER.size:
        raise ValueError("truncated SMI1 packet")
    (magic, version, profile, count, expected, stride, errors, period, mask, destination,
     _, read_pc, marker_pc, break_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    first = FIRST if profile >= FIRST else SCOUT_FIRST
    selection = profile - first
    masked = selection >= 4
    falling = selection % 4 >= 2
    descriptor = DESCRIPTOR[2]
    if (magic != b"SMI1" or version != 1 or not 0 <= selection < 8
            or not 0 <= count <= expected == ROWS or stride != FIXED_STRIDE + descriptor.size
            or len(raw) != HEADER.size + count * stride + FOOTER.size
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SMI1 packet")
    idle_mi, origin = FOOTER.unpack_from(raw, len(raw) - FOOTER.size)
    rows = []
    for i in range(count):
        offset = HEADER.size + i * stride
        words = ROW.unpack_from(raw, offset)
        pad, slot = EXTRA.unpack_from(raw, offset + ROW.size)
        proof = PRECISE_SHARED_ORIGIN.unpack_from(raw, offset + ROW.size + EXTRA.size)
        target, marker, rd, wr, mem, dram = descriptor.unpack_from(raw, offset + FIXED_STRIDE)
        cell = i if profile & 1 else ROWS - 1 - i
        group, arm = divmod(cell, len(ARMS))
        phase, placement = divmod(group, PADS * BANKS)
        expected_pad, bank = divmod(placement, BANKS)
        if ((words[0], words[1], words[2], proof[0], pad, slot, marker) !=
                (arm, bank, 8, phase, expected_pad, marker_pc // 4 + pad, 2 if falling else 1)):
            raise ValueError(f"invalid SMI1 visit {i}")
        kind = ARMS[arm]
        r = decode_visit(words, kind)
        r.update(index=i, arm_index=arm, pad=pad, marker_slot=slot, target_cpu=target,
                 original_lengths=(rd, wr), original_cursor=(mem, dram))
        clocks = (origin, *proof)
        if kind == "cause" and falling and not masked:
            clocks = (*clocks[:10], *(cause ^ 0x400 for cause in proof[9:]))
        r.update(precise_clocks(r, clocks))
        r.pop("offer_from_edge_qcount", None)
        r.pop("probe_from_edge_qcount", None)
        if kind == "cause":
            r["cause_samples"] = proof[9:]
        else:
            r.pop("cause_samples", None)
            value, a, b, c = proof[9:13]
            train = proof[6:9]
            issue = count_clock(r, train[2], train[1], train[0]) + 2
            returned = count_clock(r, a, b, a)
            bit = 0x80 if kind.startswith("status") else 1
            r.update(value=value, asserted=bool(value & bit), changed=bool(value & bit) != falling,
                     issue_qcount=issue, return_qcount=returned, response_qcount=returned - issue,
                     read_open=train, read_close=(a, b, c), issue_phase=(phase + issue // 2) % 3)
        rows.append(r)
    return dict(profile=profile, count=count, expected=expected, errors=errors, mask=mask, masked=masked,
                falling=falling, period=period, destination=destination, marker_pc=marker_pc,
                terminal_pc=break_pc, code=code, release_pc=release_pc, read_pc=read_pc, initial_ri=initial_ri,
                final_ri=final_ri, vi_before=video[:14], vi_after=video[14:], idle_mi=idle_mi, origin=origin,
                mailbox=mailbox, rows=rows)


def groups(packet):
    def edges(taps):
        old = [r for r in taps if not r["changed"]]
        new = [r for r in taps if r["changed"]]
        return dict(
            issue=[old[-1]["issue_qcount"] if old else None, new[0]["issue_qcount"] if new else None],
            returned=[old[-1]["return_qcount"] if old else None, new[0]["return_qcount"] if new else None],
        )

    cells = defaultdict(list)
    for r in packet["rows"]:
        cells[(r["actual_phase"], r["pad"], r["bank"])].append(r)
    for (phase, pad, bank), records in sorted(cells.items()):
        cause = [r["marker_from_issue_qcount"] for r in records if "marker_from_issue_qcount" in r]
        cell = dict(phase=phase, pad=pad, bank=bank,
                    cause_intersection=[max(lo for lo, _ in cause), min(hi for _, hi in cause)]
                    if len(cause) == 2 else None)
        for kind in ("mi", "status"):
            taps = sorted((r for r in records if r["arm"] == kind), key=lambda r: r["issue_qcount"])
            cell[kind] = dict(
                **edges(taps),
                by_issue_phase=[edges([r for r in taps if r["issue_phase"] == k]) for k in range(3)],
                taps=[(r["issue_qcount"], r["return_qcount"], r["value"]) for r in taps],
                inert=[(r["issue_qcount"], r["return_qcount"], r["value"])
                       for r in records if r["arm"] == kind + "-inert"],
            )
        yield cell


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packets", nargs="+", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    packets = [decode(path.read_bytes()) for path in args.packets]
    for packet in packets:
        packet["groups"] = list(groups(packet))
        print(packet["profile"], packet["count"], packet["expected"], f"{packet['errors']:#x}",
              dict(Counter(r["errors"] for r in packet["rows"])))
        print("phase pad BANK  Cause bracket  MI last-old/first-new  STATUS last-old/first-new")
        for g in packet["groups"]:
            print(g["phase"], g["pad"], g["bank"], g["cause_intersection"], g["mi"]["issue"], g["status"]["issue"])
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return int(any(p["count"] != p["expected"] or p["errors"] for p in packets))


if __name__ == "__main__":
    raise SystemExit(main())
