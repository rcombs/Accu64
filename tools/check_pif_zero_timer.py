#!/usr/bin/env python3
"""Decode #1286 PZT1 timer-to-EPC observations in the post-boot zero suffix."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_pif_zero_fetch import delta, ticks, well_formed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">116I")
ROW = Struct(">56I")
ARMS = ("nop", "imem", "dmem", "sham", "after-imem", "cached", "sp", "ram-rehearsal")
KINDS = ("missed", "interior", "boundary", "resident-return", "control")
CPU = ("status", "compare", "cause", "count", "epc", "taglo", "taghi", "vector_jump", "vector_slot", "mi_mask")


def row(raw, arms):
    source, phase, offset, target, flags, kind, word, aperture = raw[:8]
    if source >= len(arms) or kind >= len(KINDS):
        raise ValueError("Invalid PZT1 arm or EPC classification")
    first = raw[14:41]
    (enabled, requested, compare, launch0, launch1, ri, ri_open, entry, epc,
     cause, exception_sr, interrupt_compare, interrupt_ri, ack, return_cause) = raw[41:]
    anchor_open, anchor_close, opening, closing = first[5:8], first[8:11], first[12:15], first[15:18]
    sampled = all(map(well_formed, (anchor_open, anchor_close, opening, closing)))
    relative = ticks(anchor_close, 0, opening, 2) if sampled else None
    half = delta(launch1, launch0) & 1
    deadline = 2 * delta(compare, launch1) - half if sampled else None
    return dict(source=arms[source], phase=phase, phase_from_anchor=relative % 6 if relative is not None else None,
                phase_offset=relative, offset=offset, target=target, flags=flags, kind=KINDS[kind], word=word,
                aperture=bool(aperture), scratch=raw[8:14], pre_status=first[0], pre_mi=first[1],
                quiet=first[2], bank=first[3:5], anchor_open=anchor_open, anchor_close=anchor_close,
                anchor_value=first[11], opening=opening, closing=closing, mark=first[18],
                post_status=first[20], post_mi=first[21], post_count=first[22], line=first[24:26],
                enabled=enabled, requested=requested, compare=compare, launch=(launch0, launch1),
                launch_half=half, deadline_clocks=deadline, ri=ri, ri_open=ri_open,
                irq_entry=entry, entry_after_compare=delta(entry, compare) if cause & 0x8000 else None,
                epc=epc, cause=cause, bd=bool(cause >> 31), exception_sr=exception_sr,
                interrupt_compare=interrupt_compare, interrupt_ri=interrupt_ri, ack=ack, return_cause=return_cause)


def transitions(rows):
    groups = defaultdict(list)
    for r in rows:
        if r["source"] not in ("cached", "sp"):
            group = (r["offset"] + r["phase"] // 2 - 716) // 177
            groups[r["source"], r["phase"], group].append(r)
    brackets = {}
    for (source, phase, group), samples in sorted(groups.items()):
        before, after = group + 2, group + 3
        low = [r["offset"] for r in samples if r["word"] == before and r["kind"] == "interior"]
        high = [r["offset"] for r in samples if r["word"] == after and r["kind"] == "interior"]
        lower, upper = max(low, default=None), min(high, default=None)
        brackets[source, phase, group] = dict(
            source=source, phase=phase, group=group, from_word=before, to_word=after,
            launch_half=samples[0]["launch_half"], last_compare_offset=lower, next_compare_offset=upper,
            complete=len(low) + len(high) == 8 and lower is not None and upper == lower + 1
                     and all(r["aperture"] and r["launch_half"] == samples[0]["launch_half"] for r in samples),
        )
    for (source, phase, group), bracket in brackets.items():
        for name, reference in (("shift", ("nop", phase, group)), ("spacing", (source, phase, group - 1))):
            base = brackets.get(reference)
            if bracket["complete"] and base and base["complete"]:
                bracket[name] = 2 * (bracket["last_compare_offset"] - base["last_compare_offset"])
    return list(brackets.values())


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1286, 0, "PZT1"):
            raise ValueError("Expected a #1286 PZT1 mailbox")
    if len(data) < HEADER.size + ROW.size:
        raise ValueError("Truncated PZT1 packet")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, flags, elapsed, entry_pc, return_pc = h[:8]
    if (magic != 0x505A5431 or version not in (1, 2) or profile not in (7, 8) or count > 661
            or len(data) != HEADER.size + (1 + count) * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid PZT1 packet")
    arms = ARMS[:4] + ARMS[5:] if version == 1 else ARMS
    rows = [row(words, arms) for words in ROW.iter_unpack(data[HEADER.size + ROW.size:])]
    return dict(version=version, profile=profile, count=count, flags=flags, elapsed=elapsed, entry=entry_pc,
                return_pc=return_pc, si=h[8:10], mi=h[10:12], dram=h[12:14], control=h[14:16],
                ram_diff=h[16], initial_words=h[38:44], restored_words=h[44:50],
                cpu_before=dict(zip(CPU, h[18:28], strict=True)), cpu_after=dict(zip(CPU, h[28:38], strict=True)),
                mailbox=mailbox, rehearsal=row(ROW.unpack_from(data, HEADER.size), arms),
                rows=rows, transitions=transitions(rows) if version == 2 else [])


def check(packet):
    if (packet["flags"] or packet["ram_diff"] or packet["count"] == 0 or
            packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"PZT1 selector {packet['profile']} flags {packet['flags']:#x}, {packet['count']} visits")
    if packet["version"] == 2 and packet["count"] != 661:
        raise ValueError("Incomplete scored PZT1 sweep")
    if packet["version"] == 2 and (
            len(packet["transitions"]) != 78 or any(
                not edge["complete"] or edge["shift"] != (6 if edge["source"] in ("imem", "dmem") else 0)
                or edge.get("spacing", 354) != 354 for edge in packet["transitions"])):
        raise ValueError("PZT1 matched interior edge displacement or spacing changed")
    for r in (packet["rehearsal"], *packet["rows"]):
        if r["flags"] or r["mark"] != 0x53A9 or r["requested"] != r["offset"]:
            raise ValueError(f"PZT1 {r['source']} phase {r['phase']} failed its fixture check")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
