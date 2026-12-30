#!/usr/bin/env python3
"""Decode the SWR1 uncached successor-width extension."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s39I")
ROW = Struct(">44I")
ID = 4067
OPS = ("alu", "lb", "lhu", "lw", "lwu", "ld")
ALU_CLOCKS = 30
MI_ADDED = (11, 12, 12)


def delta(a, b):
    return (a - b) & 0xffffffff


def half(point):
    return delta(point[1], point[0]) - 1


def decode(blob):
    mailbox = None
    if blob[:4] == b"ASMB":
        mailbox, blob = decode_mailbox(blob)
    (magic, version, parameter, count, expected, flags, origin, elapsed, store, slots,
     address, mi_before, mi_after, sp_before, sp_after, *saved) = HEADER.unpack_from(blob)
    if (magic != b"SRD1" or version != 1 or parameter not in range(5) or count > expected
            or len(blob) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0)):
        raise ValueError("invalid SRD1 header")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        sink, gap, post, op, follow, bad, epoch, phase, target, source = w[:10]
        if sink not in (0, 1) or op >= len(OPS) or phase >= 6 or post > 1 or follow > 1:
            raise ValueError(f"invalid SRD1 visit {i}")
        opened, closed = w[16:19], w[19:22]
        bank = w[12:16]
        clocks = 2 * delta(closed[0], opened[0]) + half(closed) - half(opened)
        realized = (2 * (delta(opened[0], origin) % 3) + half(opened)) % 6
        rows.append(dict(index=i, sink=sink, gap=gap, post=post, op=OPS[op], follow=follow,
                         flags=bad, origin=epoch, phase=phase, realized_phase=realized,
                         store_address=target, load_address=source, store_pc=store,
                         load_pc=slots + gap * 4, mi_pc=slots + (gap + 2) * 4,
                         bank=bank, opening_age=[delta(opened[0], bank[1]), delta(opened[0], bank[0])],
                         opened=opened, closed=closed, clocks=clocks, seeds=w[23:25],
                         tags=w[25:30], data=(w[30] << 32) | w[31], mi_value=w[32],
                         sink_words=w[34:40], source_words=w[40:44]))
    return dict(mailbox=mailbox, parameter=parameter, count=count, expected=expected, flags=flags,
                origin=origin, elapsed_count=elapsed, store=store, slots=slots, read_address=address,
                mi=[mi_before, mi_after], sp=[sp_before, sp_after], saved=saved[:-1], rows=rows)


def matched(rows):
    return (len({r["bank"][2] for r in rows}) == 1 and
            max(r["opening_age"][0] for r in rows) <= min(r["opening_age"][1] for r in rows))


def compare(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"] and r["phase"] == r["realized_phase"]:
            group = groups[r["sink"], r["gap"], r["phase"]]
            key = r["post"], r["op"], r["follow"]
            if key in group:
                raise ValueError(f'duplicate SRD1 visit {r["index"]}')
            group[key] = r
    widths, mi, unmatched = [], [], []
    for (sink, gap, phase), group in sorted(groups.items()):
        for op in OPS[1:]:
            keys = ((0, "alu", 0), (1, "alu", 0), (0, op, 0), (1, op, 0))
            if not all(k in group for k in keys):
                continue
            quartet = [group[k] for k in keys]
            if not matched(quartet):
                unmatched.append([r["index"] for r in quartet])
                continue
            a, w, r, both = (x["clocks"] for x in quartet)
            widths.append(dict(sink=sink, gap=gap, phase=phase, op=op, isolated=r - a, absolute=both,
                               interaction=both - r - w + a, cells=[x["index"] for x in quartet]))
        for post in (0, 1):
            for op in ("alu", "lw", "ld"):
                if (post, op, 1) not in group or (post, op, 0) not in group:
                    continue
                without, with_mi = (group[post, op, follow] for follow in (0, 1))
                if not matched([without, with_mi]):
                    unmatched.append([without["index"], with_mi["index"]])
                    continue
                issue = (phase + gap + 2 + without["clocks"] - ALU_CLOCKS) % 3
                increment = with_mi["clocks"] - without["clocks"]
                mi.append(dict(sink=sink, gap=gap, phase=phase, post=post, op=op,
                               inferred_issue_phase=issue, extra=increment,
                               beyond_isolated=increment - MI_ADDED[issue],
                               cells=[without["index"], with_mi["index"]]))
    return widths, mi, unmatched


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.input.read_bytes())
    widths, mi, unmatched = compare(packet)
    packet.update(widths=widths, mi_follow=mi, unmatched=unmatched)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f'SRD1 /{packet["parameter"]}: {packet["count"]}/{packet["expected"]}, flags {packet["flags"]:#x}')
    print("row flags", dict(Counter(r["flags"] for r in packet["rows"])))
    for op in OPS[1:]:
        values = [c for c in widths if c["op"] == op]
        if values:
            print(op, "isolated", sorted({x["isolated"] for x in values}),
                  "peak interaction", max(x["interaction"] for x in values))
    print("width quartets", len(widths), "MI pairs", len(mi), "unmatched", len(unmatched))
    for op in ("alu", "lw", "ld"):
        print(op, "MI residuals", dict(sorted(Counter(c["beyond_isolated"] for c in mi if c["op"] == op).items())))
    if args.check and (packet["count"] != packet["expected"] or packet["flags"] or unmatched
                       or any(row["flags"] for row in packet["rows"]) or not passing_result(packet["mailbox"])):
        parser.exit(1, "SRD1 scope failed\n")


if __name__ == "__main__":
    main()
