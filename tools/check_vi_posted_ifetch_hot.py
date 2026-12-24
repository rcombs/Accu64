#!/usr/bin/env python3
"""Decode VIH1 and separate warm issue time from the extra refill cost."""

import argparse
import json
from collections import defaultdict
from pathlib import Path
from struct import Struct

try:
    from .check_vi_posted_ifetch import HEADER, ROW, delta, matched
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_vi_posted_ifetch import HEADER, ROW, delta, matched
    from scope_mailbox import decode as decode_mailbox


WITNESS = Struct(">13I")
PATTERNS = ("alu", "independent", "dependent")
PLANS = [(pattern, prior, final) for pattern in PATTERNS for prior in range(3) for final in range(2)]
PLANS += [("lone", prior, 0) for prior in range(2)]
VISITS = len(PLANS) * 6 * 2
METRICS = ("successor_cycles", "read_cycles", "total_cycles")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["raw_magic"], mailbox["id"], mailbox["parameter"]) != (0, "VIH1", 2469, 5):
            raise ValueError("Expected a #2469/5 VIH1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VIH1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip("magic version stride expected complete flags elapsed full entry boundary next read age mask status".split(), h))
    rows_end = HEADER.size + p["complete"] * ROW.size
    if ((p["magic"], p["version"], p["stride"], p["full"], p["expected"]) !=
            (int.from_bytes(b"VIH1", "big"), 1, ROW.size, 5, 2 * VISITS) or p["complete"] > p["expected"]
            or len(raw) != rows_end + WITNESS.size * p["complete"]):
        raise ValueError("Invalid VIH1 layout")
    p.update(mailbox=mailbox, video_saved=h[15:29], video_live=h[29:43],
             video_restored=h[43:57], before=h[57:69], after=h[69:81], rows=[])
    for index, r in enumerate(ROW.iter_unpack(raw[HEADER.size:rows_end])):
        visit, cell = divmod(index, VISITS)
        if visit:
            cell = VISITS - cell - 1
        plan, sample = divmod(cell, 12)
        phase, cold = divmod(sample, 2)
        pattern, prior, final = PLANS[plan]
        mode = 1 if pattern == "lone" else PATTERNS.index(pattern)
        if r[:5] != (visit, plan, prior + final, mode, cold) or r[10] != phase:
            raise ValueError(f"Unexpected VIH1 visit at row {index}")
        w = WITNESS.unpack_from(raw, rows_end + index * WITNESS.size)
        c = r[18:28]
        halves = tuple(delta(c[i+1], c[i]) - 1 for i in (0, 4, 7))
        clock_valid = (all(half in (0, 1) for half in halves)
                       and tuple(delta(c[i+2], c[i]) for i in (0, 4, 7)) == (4, 3, 3))
        successor = 2 * delta(c[4], c[2]) + halves[1] - halves[0] if clock_valid else None
        read = 2 * delta(c[7], c[6]) + halves[2] - halves[1] if clock_valid else None
        p["rows"].append(dict(index=index, visit=visit, plan=plan, pattern=pattern, prior=prior, final=final,
                              phase=phase, cold=cold, flags=r[5], mi_before=r[6], mi_after=r[7],
                              cause_before=r[8], cause_after=r[9], invalidate=r[11], ri=r[12:16],
                              beam=r[16:18], stamps=c, pre_tags=r[28:31], post_tags=r[31:34], control=r[34],
                              age=(delta(c[2], r[13]), delta(c[2], r[12])) if r[12] or r[13] else None,
                              origin=w[0], d_pre=w[1], d_post=w[2], loaded=w[3:6], alu=w[6],
                              vi_initial=w[7:10], vi_after=w[10:13], clock_valid=clock_valid,
                              phase_actual=(2 * (((c[2] - w[0]) & 0xffffffff) % 3) + halves[0]) % 6,
                              pre_count=delta(c[3], c[2]), boundary_count=delta(c[4], c[3]),
                              successor_cycles=successor, read_cycles=read,
                              total_cycles=successor + 6 + read if clock_valid else None))
    return p


def contrasts(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        cells[row["visit"], row["phase"]][row["plan"], row["cold"]] = row
    for (visit, phase), group in sorted(cells.items()):
        for plan, (pattern, prior, final) in enumerate(PLANS):
            controls = [("prior_writes", PLANS.index((pattern, 0, final)))]
            if pattern in PATTERNS[1:]:
                controls.append(("inputs", PLANS.index((PATTERNS[PATTERNS.index(pattern)-1], prior, final))))
            for kind, base in controls:
                keys = (base, 0), (base, 1), (plan, 0), (plan, 1)
                if any(k not in group for k in keys):
                    continue
                warm_base, cold_base, warm, cold = arms = [group[k] for k in keys]
                measures = {}
                for name in METRICS:
                    if all(r[name] is not None for r in arms):
                        warm_delta = warm[name] - warm_base[name]
                        refill = cold[name] - warm[name]
                        measures[name] = dict(warm_delta=warm_delta, refill=refill,
                                              interaction=refill - (cold_base[name] - warm_base[name]))
                yield dict(visit=visit, phase=phase, plan=plan, reference=base, kind=kind,
                           matched=matched(*arms) and len({r["origin"] for r in arms}) == 1, measures=measures)


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or
            packet["video_live"][0] != 0 or packet["video_live"][9:11] != (0, 0x03ff0000) or
            any(r["flags"] or not r["clock_valid"] or r["phase_actual"] != r["phase"] for r in packet["rows"])):
        raise ValueError(f"VIH1 flags {packet['flags']:#x}, {packet['complete']}/{packet['expected']} complete")
    if packet["mailbox"]:
        kind, value, lower, upper = packet["mailbox"]["result"]
        if kind != 8 or not delta(lower, 0) <= delta(value, 0) <= delta(upper, 0):
            raise ValueError(f"VIH1 timing grade {packet['mailbox']['result']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["contrasts"] = list(contrasts(p))
        print(json.dumps(p, indent=2))
        if args.check:
            check(p)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
