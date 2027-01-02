#!/usr/bin/env python3
"""Decode the #4148 LSF1 IMEM return-side LSU scope."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_cpu_timing import MASK, exact_cycles
from check_sp_product_store_return import GUARD, HEADER, HI, LINK, LO, RI
from scope_mailbox import decode as decode_mailbox

TEST = 4148
ROW = Struct(">35I")
RELOADS = ("pair", "first", "second", "registers",
           "alias-xor", "alias-dependent-xor", "alias-lw", "alias-sw-sham", "alias-sw",
           "other-xor", "other-dependent-xor", "other-lw", "other-sw-sham", "other-sw")
WRITEBACK_SEED = 0x227CAD67
FOLLOWER_SHAM = {"alias-dependent-xor": "alias-xor", "alias-lw": "alias-xor", "alias-sw": "alias-sw-sham",
                 "other-dependent-xor": "other-xor", "other-lw": "other-xor", "other-sw": "other-sw-sham"}


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "LSF1"):
            raise ValueError("Expected a completed #4148 LSF1 mailbox")
    magic, version, profile, stride, expected, count, flags, origin, elapsed, *setup = HEADER.unpack_from(data)
    schedule = list(product(range(2), range(len(RELOADS)), (1, 4), range(6)))
    if profile == 2:
        schedule.reverse()
    if (magic != b"LSF1" or version != 1 or profile not in (0, 1, 2) or stride != ROW.size
            or expected != len(schedule) or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect LSF1 layout or selector")
    rows = []
    for (stores, reload, calls, phase), word in zip(schedule[:count], ROW.iter_unpack(data[HEADER.size:]), strict=True):
        form, observed_calls, observed_phase, errors, clocks = word[:5]
        lower, upper, ri_open, ri_close, ri_stamp = word[5:10]
        stamps, values, backing, fence = word[10:16], word[16:24], word[24:28], word[28:30]
        case, other_second, other_first, writeback, guard = word[30:]
        if (case, observed_calls, observed_phase, form) != (reload, calls, phase, 512 if stores else 3584):
            raise ValueError(f"Unexpected LSF1 row {word[:5]}")
        index = ((stamps[2] - origin) & MASK) % 3
        half = ((stamps[1] - stamps[0]) & MASK) - 1
        age = (stamps[2] - upper) & MASK
        bank_valid = (320 <= age <= 400 and ((ri_stamp - lower) & MASK) < 2400
                      and ri_open == ri_close == RI and ((upper - lower) & MASK) <= 128)
        expected_write = HI if RELOADS[case] in ("alias-sw", "other-sw") else WRITEBACK_SEED
        valid = (bank_valid and 2 * index + half == phase and exact_cycles(stamps) == clocks
                 and values == (LO, HI, HI, LO, LINK, calls, 0, 1)
                 and backing == (GUARD, HI, LO, GUARD ^ MASK) and fence == (GUARD, GUARD)
                 and (other_second, other_first, writeback, guard) == (LO, HI, expected_write, GUARD))
        rows.append(dict(stores=stores, reload=RELOADS[reload], calls=calls, phase=phase, clocks=clocks,
                         flags=errors, observed=2 * index + half, stamps=stamps, bank=(lower, upper),
                         ri=(ri_open, ri_close, ri_stamp), age=age, values=values, backing=backing, fence=fence,
                         other_second=other_second, other_first=other_first, writeback=writeback,
                         guard=guard, valid=valid))
    runner, caller, leaf, backing, h_sync, leap, restored = setup[:7]
    return dict(profile=profile, expected=expected, count=count, flags=flags, origin=origin, elapsed=elapsed,
                runner=runner, caller=caller, leaf=leaf, backing=backing, h_sync=h_sync, leap=leap, restored=restored,
                before=setup[7:14], after=setup[14:], mailbox=mailbox, rows=rows)


def signed(report):
    clocks = {(r["stores"], r["reload"], r["calls"], r["phase"]): r["clocks"] for r in report["rows"] if r["valid"]}
    for calls, phase in product((1, 4), range(6)):
        if not all((s, k, calls, phase) in clocks for s, k in product((0, 1), RELOADS)):
            continue
        quiet, active = ({k: clocks[s, k, calls, phase] for k in RELOADS} for s in (0, 1))
        penalty = {k: active[k] - quiet[k] for k in RELOADS}
        first = penalty["first"] - penalty["registers"]
        second = penalty["second"] - penalty["registers"]
        both = penalty["pair"] - penalty["registers"]
        yield dict(calls=calls, phase=phase, leaf_store_penalty=penalty,
                   first_interaction=first, second_interaction=second, pair_interaction=both,
                   joint_lw=both - first - second,
                   quiet_follower={k: quiet[k] - quiet[v] for k, v in FOLLOWER_SHAM.items()},
                   active_follower={k: active[k] - active[v] for k, v in FOLLOWER_SHAM.items()},
                   follower_interaction={k: penalty[k] - penalty[v] for k, v in FOLLOWER_SHAM.items()},
                   alias_interaction={k: penalty[f"alias-{k}"] - penalty[f"other-{k}"]
                                      for k in ("xor", "dependent-xor", "lw", "sw")})


def check(report):
    if (report["flags"] or report["count"] != report["expected"] or not report["restored"]
            or report["h_sync"] != 3093 or report["leap"] != 0x0C150C15
            or report["mailbox"] and not passing_result(report["mailbox"]["result"])):
        raise ValueError("LSF1 failed its ROM verdict or device setup checks")
    for row in report["rows"]:
        if row["flags"] or not row["valid"]:
            raise ValueError(f"Invalid LSF1 row: {row}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    if args.check:
        check(report)
    report["signed"] = list(signed(report))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
