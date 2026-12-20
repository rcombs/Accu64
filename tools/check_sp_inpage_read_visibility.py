"""Summarize BRV1 one-shot DMEM and DMA_BUSY apertures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .check_sp_read_victims_refresh import GUARD, OLD, edge, project, rel
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_read_victims_refresh import GUARD, OLD, edge, project, rel
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">23I")
ROW = struct.Struct(">2H40I")
BUSY, CONTROL = 0x1000, 0x1001


def observation(target, value):
    if target == CONTROL:
        return "guard" if value == GUARD else "invalid"
    if target == BUSY:
        return {0: "clear", 1: "busy"}.get(value, "invalid")
    fresh = OLD + target // 4
    if value == fresh:
        return "new"
    if value == fresh ^ 0xFFFFFFFF:
        return "old"
    diff = fresh ^ value
    return "mixed" if all((diff >> shift & 255) in (0, 255) for shift in range(0, 32, 8)) else "invalid"


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2481, 0, "BRV1"):
            raise ValueError("Expected the #2481 BRV1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated BRV1 packet")
    magic, version, stride, count, complete, flags, profile, elapsed, *layout = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x42525631, 1, ROW.size) or profile not in (0, 1, 2, 3):
        raise ValueError("Unknown BRV1 profile or row size")
    if complete > count or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Invalid BRV1 packet length")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("BRV1 mailbox profile mismatch")

    source, local, length, delay, offer, terminal, cpu_release, period, *devices = layout
    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        target, slot, visit, flags_row, offset, polarity, parked, gate, initial = w[:9]
        if not 2 <= slot < 145 or polarity > 1 or (target not in (BUSY, CONTROL) and
                                                   (target >= length or target % 4)):
            raise ValueError(f"Invalid tap in BRV1 row {len(rows)}")
        pre = [edge(w[j:j + 3]) for j in (9, 12, 15)]
        post = [edge(w[j:j + 3]) for j in (21, 24)]
        irq, stage, release = w[27:29], w[29], w[30:32]
        phase, steps = project(pre, post, period) if stage == 7 else (None, [])
        anchor = pre[-1]["count"][1]
        age = (phase[0] - rel(release[1], anchor), phase[1] - rel(release[0], anchor)) if phase else None
        quiet, instruction, value, status, pc, mem, dram, rdlen, mi, ack = w[32:]
        rows.append(dict(target=target, slot=slot, visit=visit, flags=flags_row, offset=rel(offset, 0),
                         polarity=polarity, parked=parked, gate=gate, initial=initial, pre=pre,
                         first_post=edge(w[18:21]), post=post, steps=steps, stage=stage, release=release,
                         bank_from_release=age, irq=irq, irq_from_release=(rel(irq[0], release[1]), rel(irq[1], release[0])),
                         quiet=quiet, instruction=instruction, value=value, state=observation(target, value),
                         status=status, pc=pc, mem=mem, dram=dram, rdlen=rdlen, mi=mi, ack=ack))
    return dict(count=count, complete=complete, flags=flags, profile=profile, elapsed=elapsed, source=source,
                local=local, length=length, delay=delay, offer=offer, terminal=terminal, cpu_release=cpu_release,
                period=period, vi=devices[:5], ri=devices[5:], rows=rows, mailbox=mailbox)


def print_apertures(rows):
    groups = defaultdict(list)
    phases = defaultdict(list)
    for row in rows:
        if row["flags"] or row["bank_from_release"] is None:
            print(f"  interrupted {row['offset']:4} BANK {row['polarity']} slot {row['slot']:3} "
                  f"target {row['target']:#x}, flags={row['flags']:#x}, stage={row['stage']}")
        else:
            groups[row["offset"], row["polarity"], row["target"]].append(row)
            phases[row["offset"], row["polarity"]].append(row["bank_from_release"])
    for (offset, polarity), brackets in sorted(phases.items()):
        print(f"  {offset:4} BANK {polarity} edge after release "
              f"{min(lo for lo, _ in brackets)}..{max(hi for _, hi in brackets)} Count")
    for (offset, polarity, target), group in sorted(groups.items()):
        label = {BUSY: "BUSY", CONTROL: "ctrl"}.get(target, str(target))
        prefix = f"  {offset:4} BANK {polarity} {label:>4}"
        samples = defaultdict(set)
        for row in group:
            samples[row["state"]].add(row["slot"])
        if target == CONTROL:
            print(prefix, {state: sorted(slots) for state, slots in samples.items()})
            continue
        lo_label, hi_label = ("busy", "clear") if target == BUSY else ("old", "new")
        lo = max(samples.pop(lo_label, ()), default=None)
        hi = min(samples.pop(hi_label, ()), default=None)
        aperture = "open" if lo is None or hi is None else "overlapping" if lo >= hi else "bracketed"
        extras = {state: sorted(slots) for state, slots in samples.items()}
        print(prefix, f"{aperture} {lo_label}={lo} {hi_label}={hi}" + (f" {extras}" if extras else ""))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true", help="emit full rows and BANK brackets")
    args = parser.parse_args()
    for path in args.packet:
        packet = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(path=str(path), **packet)))
            continue
        print(f"{path}: {packet['complete']}/{packet['count']} flags={packet['flags']:#x} "
              f"elapsed={packet['elapsed'] / 46875:.1f} ms")
        print_apertures(packet["rows"])


if __name__ == "__main__":
    main()
