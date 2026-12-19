#!/usr/bin/env python3
"""Decode the #2433 PSR1 CPU register / SP DMA return crossover."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER_V1 = Struct(">16I")
ROW_V1 = Struct(">49I")
HEADER = Struct(">17I")
ROW = Struct(">50I")
SLOTS = (12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 35, 43, 51, 84)
ARMS = ("dry-a", "mi", "status", "dry-b")
OBSERVERS = ("words", "busy", "marked")
IP2 = 0x400


def elapsed(start, end):
    return (end - start) & 0xffffffff


def relative(origin, time):
    return ((time - origin + 0x80000000) & 0xffffffff) - 0x80000000


def band(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def decode(data):
    _, version = Struct(">II").unpack_from(data)
    provisional = version == 1
    header = HEADER_V1 if provisional else HEADER
    row = ROW_V1 if provisional else ROW
    slots = (*SLOTS[:12], 40, 47, 58) if provisional else SLOTS
    (magic, version, count, stride, flags, pc, source, vi, h, v, offer_slots,
     marker, old, head, short, long, *extra) = header.unpack_from(data)
    if magic != 0x50535231 or version not in (1, 2) or stride != row.size or len(data) != header.size + count * stride:
        raise ValueError("invalid PSR1 packet framing")
    rows = []
    for words in row.iter_unpack(data[header.size:]):
        if provisional:
            words = (*words[:24], 99, *words[24:])
        (target, phase, edge_lo, edge_hi, ri_lo, ri_hi, release_lo, release_hi, open_, close, value,
         cause_before, cause_after, irq_lo, irq_hi, cause_lo, cause_hi, runway, _, _, source_ptr,
         prime_lo, prime_hi, prime_word, gate, visit, length, observer, arm, cycles, row_flags, ri_after,
         status, cursor, mi, *samples) = words
        open_half = 2 - elapsed(cause_lo, open_)
        close_half = elapsed(close, cause_hi) - 1
        open_age = elapsed(release_lo, open_)
        taps = dict(zip(slots, samples, strict=True))
        certified = []
        if observer == 2 and cause_before & IP2 and any(taps[slot] == head for slot in slots[:6] if slot < marker):
            # SGI RSP guide chapter 2. One scalar per RCP cycle, at 3 CPU
            # clocks per 2 RCP cycles. Round the earliest sample down.
            # CPU release stamp is followed by SUBU, BLTZ and NOP before SW.
            # Leave four CPU clocks from the opening MFC0 to the actual LW.
            certified = [slot for slot in slots[6:] if taps[slot] == old
                         and (offer_slots + slot) * 3 // 2 + 3 > 2 * open_age + open_half + 4]
        rows.append(dict(
            visit=visit, length=length, observer=OBSERVERS[observer], arm=ARMS[arm], phase=phase,
            programmed_cycles=cycles, target=target, runway=runway, gate=gate, flags=row_flags,
            edge=[edge_lo, edge_hi], ri=[ri_lo, ri_hi, ri_after], release=[release_lo, release_hi],
            source_ptr=source_ptr, prime=[prime_lo, prime_hi], prime_word=prime_word,
            cpu=[open_, close], value=value, halves=[open_half, close_half],
            opening_phase=(open_ % 3) * 2 + open_half, opening=open_age,
            cpu_clocks=2 * elapsed(open_, close) + close_half - open_half,
            cause=[cause_before, cause_after], cause_bracket=[cause_lo, cause_hi], irq=[irq_lo, irq_hi],
            irq_age=[relative(release_hi, irq_lo), relative(release_lo, irq_hi)],
            status=status, cursor=cursor, mi=mi, samples=taps, head_before_cpu_tail_after=certified))
    return dict(sha256=sha256(data).hexdigest(), version=version, count=count, flags=flags, access_pc=pc, source=source,
                video=[vi, h, v], offer_slots=offer_slots, marker_slot=marker, old_tag=old, head=head,
                tails=dict(zip((8, 128, 256), (short, long, *extra))), slots=slots, rows=rows)


def phase_key(r):
    return (r["phase"], *r["ri"][:2], elapsed(*r["edge"]), elapsed(r["edge"][1], r["release"][0]),
            elapsed(*r["release"]), elapsed(*r["prime"]), elapsed(r["prime"][1], r["release"][0]),
            r["opening"], r["opening_phase"])


def configured(r):
    return (r["visit"], r["phase"], r["programmed_cycles"])


def opening_apertures(r):
    edge, release, prime = r["edge"], r["release"], r["prime"]
    return ((relative(edge[1], release[0]), relative(edge[0], release[1])),
            (relative(release[1], prime[0]), relative(release[0], prime[1])),
            (relative(release[1], r["cpu"][0]), relative(release[0], r["cpu"][0])))


def intersecting_phase(left, right):
    if (left["phase"], left["opening_phase"], left["ri"][:2]) != (
            right["phase"], right["opening_phase"], right["ri"][:2]):
        return False
    return all(max(a[0], b[0]) <= min(a[1], b[1])
               for a, b in zip(opening_apertures(left), opening_apertures(right), strict=True))


def summarize(packet):
    rows = [r for r in packet["rows"] if not r["flags"]]
    slots = packet["slots"]
    by_geometry = defaultdict(list)
    for r in rows:
        by_geometry[r["length"], r["observer"], r["arm"]].append(r)

    scheduled = {(configured(r), r["length"], r["observer"], r["arm"]): r for r in rows}
    contrasts = []
    for r in rows:
        key = configured(r)
        phase = phase_key(r)
        for control in ("dry-a", "dry-b"):
            ref = scheduled.get((key, r["length"], r["observer"], control))
            if (ref and intersecting_phase(r, ref) and
                    (r["arm"] in ("mi", "status") or (r["arm"] == "dry-b" and control == "dry-a"))):
                changed = {slot: [ref["samples"][slot], r["samples"][slot]]
                           for slot in slots if ref["samples"][slot] != r["samples"][slot]}
                contrasts.append(dict(visit=r["visit"], length=r["length"], observer=r["observer"],
                                      programmed_cycles=r["programmed_cycles"], opening=r["opening"],
                                      phase_key=phase, exact_phase=phase == phase_key(ref),
                                      apertures=[opening_apertures(r), opening_apertures(ref)],
                                      arm=r["arm"], control=control,
                                      cpu_extra_clocks=r["cpu_clocks"] - ref["cpu_clocks"], changed=changed,
                                      head_before_cpu_tail_after=r["head_before_cpu_tail_after"]))
        if r["length"] and r["observer"] == "words" and r["arm"] in ("mi", "status"):
            ref = scheduled.get((key, 0, "words", r["arm"]))
            if ref and intersecting_phase(r, ref):
                contrasts.append(dict(visit=r["visit"], length=r["length"], observer="words",
                                      programmed_cycles=r["programmed_cycles"], opening=r["opening"],
                                      phase_key=phase, exact_phase=phase == phase_key(ref),
                                      apertures=[opening_apertures(r), opening_apertures(ref)],
                                      arm=r["arm"], control="parked",
                                      cpu_extra_clocks=r["cpu_clocks"] - ref["cpu_clocks"]))

    def transition(group, slots, before):
        return {slot: dict(old_or_busy=sum(r["samples"][slot] == before for r in group), visits=len(group))
                for slot in slots}

    windows = []
    for (length, observer, arm), group in sorted(by_geometry.items()):
        windows.append(dict(length=length, observer=observer, arm=arm, visits=len(group),
                            cpu_clocks=band(r["cpu_clocks"] for r in group),
                            opening=band(r["opening"] for r in group),
                            certified=sum(bool(r["head_before_cpu_tail_after"]) for r in group),
                            slots=transition(group, slots, 1 if observer == "busy" else packet["old_tag"])))
    return dict(sha256=packet["sha256"], count=packet["count"], flags=packet["flags"],
                flagged_rows=[r for r in packet["rows"] if r["flags"]], windows=windows,
                certified=[r for r in rows if r["head_before_cpu_tail_after"]],
                contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    output = []
    failed = []
    for path in args.packet:
        packet = decode(path.read_bytes())
        output.append(summarize(packet) if args.summary else packet)
        if args.check and (packet["flags"] or packet["version"] != 2 or packet["count"] != 1184):
            failed.append(str(path))
    print(json.dumps(output[0] if len(output) == 1 else output, indent=2))
    if failed:
        parser.exit(1, "Incomplete or failing scope: " + ", ".join(failed) + "\n")


if __name__ == "__main__":
    main()
