"""Decode #1457 SCR1's uncached Count-write and immediate-store controls."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s22I")
ROW = Struct(">25I")
TARGETS = ("warm RAM", "uncached RAM", "SP DMEM", "SP IMEM")
GAPS = (0, 1, 2, 3, 5, 8)
MODES = ("retain", "zero", "nonzero")


def schedule(profile):
    cells = tuple(product(range(len(TARGETS)), range(6), GAPS, range(len(MODES))))
    for visit in range(2):
        reverse = bool(visit) != (profile == 16)
        for target, phase, gap, mode in reversed(cells) if reverse else cells:
            yield visit, target, gap, mode, phase


def domain(value, seed, opening, mode):
    old = relative(value, opening)
    new = relative(value, seed)
    if mode and 0 <= new < 1024:
        return ["new", new]
    if 0 <= old < 1024:
        return ["old", old]
    return ["unknown", value]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "SCR1"):
            raise ValueError("Expected the #1457 SCR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SCR1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, ledger,
     warm, ram, dmem, imem, boot_magic, boot_after, count0, count1, compare0, compare1,
     cause0, cause1, busy0, busy1) = HEADER.unpack_from(data)
    plan = tuple(schedule(profile))
    if (magic != b"SCR1" or version not in (1, 2) or profile not in (12, 16) or
            stride != ROW.size or expected != len(plan) or complete > expected or
            len(data) != HEADER.size + complete * ROW.size or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect SCR1 layout or selection")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, target, gap, mode, phase, bad, origin = w[:7]
        if (visit, target, gap, mode, phase) != plan[i]:
            raise ValueError(f"Unexpected SCR1 row {i}")
        opening, closing = w[7:10], w[10:13]
        lo, hi, ri_before, ri_after, seed, prime, early, late, gpr, marker, vi, done = w[13:]
        elapsed = age = early_domain = late_domain = post = None
        if done:
            if not bad and launch_phase(opening, origin) != phase:
                raise ValueError(f"Incorrect SCR1 opening phase at row {i}")
            age = [2 * relative(opening[2], hi) + (phase & 1),
                   2 * relative(opening[2], lo) + (phase & 1) + 1]
            if mode:
                post = [relative(closing[0], seed), relative(closing[1], closing[0]) - 1]
            elif not bad:
                elapsed = cycles(opening + closing)
            early_domain = domain(early, seed, opening[2], mode)
            late_domain = domain(late, seed, opening[2], mode)
        rows.append(dict(index=i, visit=visit, target=target, gap=gap, mode=mode, phase=phase,
                         flags=bad, origin=origin, open=opening, close=closing, edge=[lo, hi],
                         age=age, ri=[ri_before, ri_after], seed=seed, prime=prime, early=early,
                         late=late, gpr=gpr, marker=marker, vi=vi, done=done, elapsed=elapsed,
                         early_domain=early_domain, late_domain=late_domain, post=post))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                runner=runner, ledger=ledger, targets=[warm, ram, dmem, imem],
                boot_magic=boot_magic, boot_after=boot_after, count=[count0, count1],
                compare=[compare0, compare1], cause=[cause0, cause1], busy=[busy0, busy1],
                mailbox=mailbox, rows=rows)


def pairs(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if r["done"] and not r["flags"]:
            group = (r["visit"], r["target"], r["phase"], r["gap"])
            groups[group][r["mode"]] = r
    for (visit, target, phase, gap), group in sorted(groups.items()):
        if len(group) == len(MODES):
            lo = max(r["age"][0] for r in group.values())
            hi = min(r["age"][1] for r in group.values())
            yield dict(visit=visit, target=target, phase=phase, gap=gap, matched=lo <= hi, age=[lo, hi],
                       elapsed=group[0]["elapsed"], early=[group[i]["early_domain"] for i in range(len(MODES))],
                       late=[group[i]["late_domain"] for i in range(len(MODES))],
                       post=[group[i]["post"] for i in (1, 2)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        grouped = list(pairs(p))
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"SCR1 /{p['profile']} {p['complete']}/{p['expected']} visits, "
              f"flags {p['flags']:#x}, guest {result}, IPL3 after-reset {p['boot_after']}")
        for r in grouped:
            print(TARGETS[r["target"]], "visit", r["visit"], "phase", r["phase"], "gap", r["gap"],
                  "BANK", r["age"], "retain clocks", r["elapsed"], "early", r["early"],
                  "late", r["late"], "write Count/half", r["post"])
        if args.json:
            args.json.write_text(json.dumps(dict(packet=p, pairs=grouped), indent=2) + "\n")
        if args.check and (p["flags"] or len(grouped) * len(MODES) != p["expected"] or
                           not all(r["matched"] for r in grouped) or
                           (result and (result[0] not in (1, 8) or not result[2] <= result[1] <= result[3]))):
            raise ValueError("SCR1 qualification failed")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
