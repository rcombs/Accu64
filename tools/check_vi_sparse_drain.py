#!/usr/bin/env python3
"""Decode VSD1 store cuts, ordered reads, and the fixed-PC release sweep."""

import argparse
import json
from pathlib import Path
import struct

import scope_mailbox

HEADER = struct.Struct(">27I")
ROW = struct.Struct(">38I")
GAPS = (0, 1, 2, 4, 64)
CUTS = 3
FEEDS = 3
ARMS = CUTS + 2 * len(GAPS) * FEEDS
NOPS = CUTS + 2 * FEEDS
MASK = 0xffffffff
RELEASE_HEADER = struct.Struct(">30I")
RELEASE_ROW = struct.Struct(">41I")
RELEASE_GAPS = (9, 16, 24, *range(30, 50), 56, 64)
OBSERVERS = ("VI_CONTROL", "MI_VERSION")


def elapsed(start, end):
    return (end - start) & MASK


def half(stamp):
    return elapsed(stamp[0], stamp[1]) - 1


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short VSD1 header")
    h = HEADER.unpack_from(data)
    magic, version, test_id, stride, expected, complete, flags, ticks = h[:8]
    if (magic, version) == (0x56534431, 3):
        return decode_release(data)
    if (magic, version, stride, expected) != (0x56534431, 2, ROW.size, 12 * (NOPS + ARMS)):
        raise ValueError("unsupported VSD1 header")
    if complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("invalid VSD1 packet size")
    rows = []
    schedule = [(writes, arm, phase) for writes, count in enumerate((NOPS, ARMS))
                for arm in range(count) for phase in range(6)]
    visits = [(visit, phase, arm, writes) for visit in range(2)
              for writes, arm, phase in (reversed(schedule) if visit else schedule)]
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, phase, arm, writes, state, variant, bad, before, after = w[:9]
        target = arm if arm < CUTS else CUTS + (arm - CUTS) // FEEDS
        feed = 0 if arm < CUTS else (arm - CUTS) % FEEDS
        if w[:4] != visits[i] or (variant, state) != (target, feed):
            raise ValueError("invalid VSD1 row coordinates")
        ri, stamps = w[11:17], w[21:30]
        opening, closing = stamps[:3], stamps[3:6]
        clocks = 2 * elapsed(opening[2], closing[0]) + half(closing) - half(opening)
        rows.append(dict(visit=visit, phase=phase, arm=arm, writes=writes, state=state, variant=variant,
                         flags=bad, mi=[before, after], ri=ri, beam=w[17:19], tags=w[19:21],
                         stamps=stamps, clocks=clocks, loaded=w[30], echo=w[31],
                         control=w[34], origin=w[35], sink=w[36:38],
                         age=[elapsed(ri[1], opening[2]), elapsed(ri[0], opening[2])]))
    cells = {(r["visit"], r["phase"], r["writes"], r["arm"]): r for r in rows}
    if len(cells) != len(rows):
        raise ValueError("duplicate VSD1 row")
    cuts, drains = [], []
    for r in rows:
        visit, phase, writes, arm, state, variant = (r[k] for k in ("visit", "phase", "writes", "arm", "state", "variant"))
        if variant < CUTS and writes:
            nop = cells.get((visit, phase, 0, arm))
            if nop is not None:
                cuts.append(dict(visit=visit, phase=phase, count=5 + variant,
                                 store=r["clocks"], nop=nop["clocks"], excess=r["clocks"] - nop["clocks"]))
        if variant >= CUTS and (variant - CUTS) % 2:
            issue = cells.get((visit, phase, writes, arm - FEEDS))
            if issue is not None:
                gap = GAPS[(variant - CUTS) // 2]
                cycles = issue["clocks"]
                actual = elapsed(r["stamps"][2], r["stamps"][6])
                drains.append(dict(visit=visit, phase=phase, writes=writes, state=state, gap=gap,
                                   issue=cycles, before_gap=cycles-gap, read=r["clocks"] - cycles, total=r["clocks"],
                                   read_open_count=actual, expected_open_count=(cycles + half(r["stamps"][:3])) // 2,
                                   age=r["age"], issue_age=issue["age"]))
    code, body, feed, issue, age = h[8:13]
    return dict(id=test_id, version=version, flags=flags, expected=expected, complete=complete, elapsed=ticks,
                code=code, body=body, feed=feed, issue=issue, age=age, vi=h[13:], rows=rows, cuts=cuts, drains=drains)


def decode_release(data):
    if len(data) < RELEASE_HEADER.size:
        raise ValueError("short VSD1 release header")
    h = RELEASE_HEADER.unpack_from(data)
    _, version, test_id, stride, expected, complete, flags, ticks = h[:8]
    code, body, feed, read_pc, age = h[8:13]
    parameter, phase_origin, mi_version = h[27:30]
    schedule = [(observer, writes, arm, phase) for observer in range(len(OBSERVERS))
                for writes in range(2) for arm in range(len(RELEASE_GAPS)) for phase in range(6)]
    if (test_id, stride, expected) != (2521, RELEASE_ROW.size, 2 * len(schedule)) or parameter not in (1, 2):
        raise ValueError("unsupported VSD1 release header")
    if complete > expected or len(data) != RELEASE_HEADER.size + complete * stride:
        raise ValueError("invalid VSD1 release packet size")
    visits = [(visit, observer, writes, arm, phase) for visit in range(2) for observer, writes, arm, phase
              in (reversed(schedule) if bool(visit) ^ (parameter == 2) else schedule)]

    rows = []
    for i, w in enumerate(RELEASE_ROW.iter_unpack(data[RELEASE_HEADER.size:])):
        visit, phase, arm, writes, state, observer, bad, before, after = w[:9]
        if (visit, observer, writes, arm, phase) != visits[i] or state != 0:
            raise ValueError("invalid VSD1 release row coordinates")
        ri, stamps = w[11:17], w[21:30]
        vi_tail, early, ordered = w[38:41]
        cached_half = half(stamps[6:])
        read_half = 1 - half((early, stamps[8]))
        train = 2 * elapsed(stamps[2], stamps[6]) + cached_half - half(stamps)
        issue = 2 * elapsed(stamps[6], stamps[8]) + read_half - cached_half + 2
        vi_issue_max = 2 * elapsed(vi_tail, stamps[8]) + read_half + 2
        read = 2 * elapsed(stamps[8], stamps[3]) + half(stamps[3:]) - read_half - 1
        total = 2 * elapsed(stamps[2], stamps[3]) + half(stamps[3:]) - half(stamps)
        rows.append(dict(visit=visit, phase=phase, writes=writes, observer=OBSERVERS[observer],
                         gap=RELEASE_GAPS[arm], flags=bad, mi=[before, after], ri=ri,
                         beam=w[17:19], tags=w[19:21], stamps=stamps, vi_tail=vi_tail,
                         read_early=early, ordered=ordered, train_clocks=train,
                         last_cached_store_to_read_clocks=issue,
                         last_vi_slot_to_read_clocks=[vi_issue_max - 1, vi_issue_max],
                         read_to_dependent_completion_clocks=read, total_clocks=total,
                         loaded=w[30], echo=w[31], control=w[34], origin=w[35], sink=w[36:38],
                         age=[elapsed(ri[1], stamps[2]), elapsed(ri[0], stamps[2])]))
    return dict(id=test_id, version=version, flags=flags, expected=expected, complete=complete,
                elapsed=ticks, code=code, body=body, feed=feed, read_pc=read_pc, age=age,
                vi=h[13:27], parameter=parameter, phase_origin=phase_origin, mi_version=mi_version, rows=rows)


def summarize_release(packet):
    def span(values):
        lo, hi = min(values), max(values)
        return str(lo) if lo == hi else f"{lo}..{hi}"

    cells = {(r["visit"], r["observer"], r["phase"], r["gap"], r["writes"]): r for r in packet["rows"]}
    print(f'{packet["complete"]}/{packet["expected"]} rows, flags {packet["flags"]:#x}, '
          f'Count origin {packet["phase_origin"]:#x}, read PC {packet["read_pc"]:#x}')
    key = "read_to_dependent_completion_clocks"
    print("observer      gap   last SW → LW   NOP read    VI read     VI−NOP   VI total")
    for observer in OBSERVERS:
        for gap in RELEASE_GAPS:
            pairs = [(r, cells[(visit, obs, phase, delay, 1)])
                     for (visit, obs, phase, delay, writes), r in cells.items()
                     if not writes and obs == observer and delay == gap and (visit, obs, phase, delay, 1) in cells]
            if not pairs:
                continue
            issue = span([v["last_cached_store_to_read_clocks"] for _, v in pairs])
            nop_read = span([n[key] for n, _ in pairs])
            vi_read = span([v[key] for _, v in pairs])
            delta = span([v[key] - n[key] for n, v in pairs])
            total = span([v["total_clocks"] for _, v in pairs])
            print(f"{observer:<12} {gap:4} {issue:>14} {nop_read:>10} {vi_read:>10} {delta:>10} {total:>10}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require the complete passing fixture")
    parser.add_argument("--summary", action="store_true", help="print the release sweep timing table")
    args = parser.parse_args()
    try:
        raw = args.capture.read_bytes()
        mailbox = None
        if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, raw = scope_mailbox.decode(raw)
        packet = decode(raw)
        if mailbox and (mailbox["id"] != packet["id"] or
                        packet["version"] == 3 and mailbox["parameter"] != packet["parameter"]):
            raise ValueError("VSD1 selection differs from the mailbox")
        if args.summary:
            if packet["version"] != 3:
                raise ValueError("the summary requires the release sweep")
            summarize_release(packet)
        else:
            print(json.dumps(dict(mailbox=mailbox, **packet), indent=2))
        if args.check:
            if packet["flags"] or packet["complete"] != packet["expected"]:
                raise ValueError("VSD1 recorded a fixture failure")
            if mailbox:
                kind, value, lo, hi = mailbox["result"]
                if kind != 8 or not lo <= value <= hi:
                    raise ValueError("VSD1 guest timing result failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
