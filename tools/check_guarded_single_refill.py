#!/usr/bin/env python3
"""Decode SRG1's refill clocks and Count labels relative to guarded DPC_STATUS."""

import argparse
import json
from hashlib import sha256
from pathlib import Path
from struct import Struct

from check_single_refill import cpu_clocks, elapsed
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">22I")
ROW = Struct(">45I")
ID = 2526


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SRG1 header")
    (magic, version, stride, expected, complete, flags, ticks, profile,
     code, body, demand, prime, displaced, scratch, fcsr, vi, h, v,
     origin, after, busy_before, busy_after) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x53524731, 1, ROW.size) or profile > 2:
        raise ValueError("Invalid SRG1 header")
    if expected != (48 if profile else 12) or complete > expected:
        raise ValueError("Invalid SRG1 row count")
    if len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid SRG1 packet length")
    rows = []
    slots = 24 if profile else 12
    for ordinal, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        place, order, path, half, cold, errors, clocks, phase, backing = words[:9]
        pass_index, slot = divmod(ordinal, slots)
        reverse = pass_index ^ int(profile == 2)
        if reverse:
            slot = slots - 1 - slot
        want = slot // 2 % 6
        if (place, order, path, half, cold) != (slot // 12, reverse, 0, want & 1, slot & 1):
            raise ValueError(f"Invalid SRG1 visit at row {ordinal}")
        stamp = words[9:15]
        phase_from_count = 2 * (elapsed(origin, stamp[2]) % 3) + elapsed(stamp[0], stamp[1]) - 1
        if not errors and (phase_from_count != phase or phase != want or cpu_clocks(stamp) != clocks):
            raise ValueError(f"Inconsistent SRG1 Count phase at row {ordinal}")
        rows.append(dict(order=order, place=place, cold=bool(cold), half=half, flags=errors,
                         phase=phase, requested=want, raw_phase=2 * (stamp[2] % 3) + half,
                         rcp_residue=phase % 3, stamp=stamp, clocks=clocks,
                         edge=words[41:43], edge_age=[elapsed(s, stamp[2]) for s in words[41:43][::-1]],
                         prime=words[43], anchored=bool(words[44]), ordered=words[15],
                         ri=words[16:18], gpr=words[18:21], fpr=words[21:26], fcsr=words[26],
                         i_pre=words[27:32], i_post=words[32:37], d_pre=words[37], d_post=words[38],
                         backing=backing))
    return dict(sha256=sha256(raw).hexdigest(), expected=expected, complete=complete, flags=flags,
                ticks=ticks, profile=profile, code=code, body=body, load_pc=body + 4,
                demand=demand, prime=[prime, displaced], scratch=scratch, vi=[vi, h, v],
                saved_fcsr=fcsr, busy=[busy_before, busy_after], origin=origin, reference_after=after,
                reference_delta=elapsed(origin, after), rows=rows)


def comparisons(report):
    table = {(r["order"], r["place"], r["phase"], r["cold"]): r
             for r in report["rows"] if not r["flags"]}
    for order, place, phase, cold in sorted(table):
        if not cold or (order, place, phase, False) not in table:
            continue
        row = table[order, place, phase, True]
        hot = table[order, place, phase, False]
        lo, hi = max(row["edge_age"][0], hot["edge_age"][0]), min(row["edge_age"][1], hot["edge_age"][1])
        yield dict(order=order, place=place, phase=phase, hot=hot["clocks"], cold=row["clocks"],
                   refill_excess=row["clocks"] - hot["clocks"], matched_age=[lo, hi] if lo <= hi else None)


def check(report):
    if (report["flags"] or report["complete"] != report["expected"] or report["reference_delta"] % 3
            or any(r["flags"] for r in report["rows"])):
        raise ValueError("Incomplete or failing SRG1 witnesses")
    if "mailbox" in report:
        info = report["mailbox"]
        kind, value, lo, hi = info["result"]
        if (info["id"], info["parameter"]) != (ID, report["profile"]):
            raise ValueError("Incorrect SRG1 mailbox selection")
        if not ((kind == 1 and value == lo == hi) or (kind == 8 and lo <= value <= hi)):
            raise ValueError("Failing SRG1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = None
        if raw.startswith(MAILBOX_MAGIC):
            info, raw = decode_mailbox(raw)
        report = decode(raw)
        if info is not None:
            report["mailbox"] = info
        report["comparisons"] = list(comparisons(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
