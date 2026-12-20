#!/usr/bin/env python3
"""Decode TMR1 one-shot LoadBlock STATUS, CURRENT and TMEM cuts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_short_tmem import COUNTER_MASK, HEADER, ROW, delta, edge, read, state


PROFILES = (
    (0, 8, 80, 36, (8, 36, 72, 80)),
    (128, 52, 116, 96, (52, 84, 104, 116)),
    (256, 52, 180, 120, (52, 84, 128, 164)),
    (512, 52, 228, 120, (52, 84, 120, 152, 180, 190, 197, 204, 210, 216, 220, 228)),
)
BITS = {"gclk": 0x08, "tmem_busy": 0x10, "cmd_busy": 0x40}
OBSERVERS = {1: "terminal_current", 2: "raw_irq", 3: "status", 4: "tmem", 6: "current"}


def schedule(dense):
    for profile, (size, first, last, early, compact) in enumerate(PROFILES):
        if dense:
            ages = list(range(first, last + 1, 2))
            if size == 512:
                ages.append(197)
                ages.sort()
        else:
            ages = compact
        yield from ((profile, 3, age) for age in ages)
        yield (profile, 6, early)
        yield (profile, 6, 197)
        yield (profile, 4, early)
        yield (profile, 4, 197)
        yield (profile, 1, 0)
        yield (profile, 2, 0)


def decode(raw):
    if len(raw) < HEADER.size or raw[:4] != b"TMR1":
        raise ValueError("Invalid TMR1 header")
    (_, stride, total, complete, flags, base, end, code, plan, frame, seed, *vi) = HEADER.unpack_from(raw)
    dense = total == 2 * len(tuple(schedule(True)))
    visits = tuple(schedule(dense))
    if (stride != ROW.size or total != 2 * len(visits) or complete > total or
            len(raw) != HEADER.size + stride * total or
            (base, end, code, plan, frame, seed) != (0x1a30c0, 0x1a30d8, 0x801a6000, 0x801a6400, 0x1a3300, 0x1a3780)):
        raise ValueError("Unexpected TMR1 layout")
    if complete and vi != [0, 0, 0x03ff0000]:
        raise ValueError("Unexpected stopped VI state")

    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        phase = i // len(visits)
        profile, observer, age = visits[i if not phase else total - 1 - i]
        size = PROFILES[profile][0]
        load = bool(size)
        donor_bytes = size or 512
        cmd = [0xf3000000, (7 << 24) | ((size // 2 - 1) << 12) | 256] if load else [0, 0]
        if (w[:4] != (phase, profile, int(load), observer) or
                w[5:10] != (0x1a4800, donor_bytes, 0xfd10001f, *cmd) or
                w[10:13] != (end, age - 6 if age else 0, int(not age))):
            raise ValueError(f"Unexpected TMR1 visit or command at row {i}")
        offer = list(w[13:15])
        result = edge(w[15:21], offer)
        if not result["after"]:
            raise ValueError(f"Missing TMR1 observation at row {i}")
        clock = read(w[27:30], offer)
        if not clock:
            raise ValueError(f"Missing TMR1 idle counter at row {i}")
        before, after = (state(w[k:k + 7], offer) for k in (30, 37))
        kind = OBSERVERS[observer]
        tap = result["after"] if age else None
        rows.append(dict(phase=phase, bytes=size, observer=kind, requested_age=age, flags=w[4],
                         source=w[5], block=cmd, offer=offer, opening_mod3=offer[0] % 3,
                         offer_from_idle=delta(offer[0], clock["count"][1]), idle_clock=clock,
                         refresh=read(w[21:24], offer),
                         tap=tap, edge=result if not age else None, before=before, after=after,
                         tmem_increment=(tap["value"] - before["tmem"]) & COUNTER_MASK if kind == "tmem" else None,
                         settled_tmem=(after["tmem"] - before["tmem"]) & COUNTER_MASK,
                         ack=w[44], beam=list(w[45:47]), pixel_hash=w[47], guard_errors=list(w[48:51])))
    return dict(sha256=sha256(raw).hexdigest(), dense=dense, complete=complete,
                total=total, flags=flags, vi=vi, rows=rows)


def transitions(rows, bit):
    """Report cross-launch changes with the full enclosing read intervals."""
    result = []
    for previous, row in zip(rows, rows[1:]):
        was_set = bool(previous["tap"]["value"] & bit)
        is_set = bool(row["tap"]["value"] & bit)
        if was_set != is_set:
            result.append(dict(levels=[was_set, is_set], cuts=[previous["requested_age"], row["requested_age"]],
                               apertures=[previous["tap"]["age"], row["tap"]["age"]],
                               statuses=[previous["tap"]["value"], row["tap"]["value"]]))
    return result


def summarize(report):
    summarized = []
    for phase in range(2):
        for size, *_ in PROFILES:
            group = sorted((r for r in report["rows"] if (r["phase"], r["bytes"]) == (phase, size)),
                           key=lambda r: r["requested_age"])
            status = [r for r in group if r["observer"] == "status"]
            summarized.append(dict(phase=phase, bytes=size,
                changes={name: transitions(status, bit) for name, bit in BITS.items()},
                edges={r["observer"]: r["edge"]["bound"] for r in group if r["edge"]},
                tmem_controls=[(r["requested_age"], r["tap"]["age"], r["tmem_increment"])
                               for r in group if r["observer"] == "tmem"]))
    return summarized


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest checks")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["transitions"] = summarize(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))
    return int(args.check and (report["flags"] or report["complete"] != report["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
