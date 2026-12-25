"""Decode #1457 YRF1 Count-write timing around one I-cache refill."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s19I")
ROW = Struct(">30I")
OFFSETS = (0, 1, 2, 3, 4, 5, 12)
MODES = ("retain", "zero", "nonzero")


def schedule(profile):
    cells = tuple(product(OFFSETS, range(6), range(len(MODES)), range(2)))
    for visit in range(2):
        reverse = bool(visit) != (profile == 24)
        for offset, phase, mode, cold in reversed(cells) if reverse else cells:
            yield visit, offset, phase, mode, cold


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1457, 0, "YRF1"):
            raise ValueError("Expected the #1457 YRF1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated YRF1 header")
    (magic, version, profile, expected, complete, flags, stride, runner, body, target, donor, prime,
     count0, count1, compare0, compare1, cause0, cause1, busy0, busy1) = HEADER.unpack_from(data)
    plan = tuple(schedule(profile))
    if (magic != b"YRF1" or version not in (1, 2) or profile not in (20, 24) or
            stride != ROW.size or expected != len(plan) or complete > expected or
            len(data) != HEADER.size + complete * ROW.size or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect YRF1 layout or selection")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, offset, phase, mode, cold, bad, origin = w[:7]
        if (visit, offset, phase, mode, cold) != plan[i]:
            raise ValueError(f"Unexpected YRF1 row {i}")
        stamp = w[7:13]
        lo, hi, ri_before, ri_after, seed, observed_prime, marker, vi, done = w[13:22]
        interval = age = None
        if done:
            if not bad and launch_phase(stamp[:3], origin) != phase:
                raise ValueError(f"Incorrect YRF1 opening phase at row {i}")
            close_half = relative(stamp[4], stamp[3]) - 1
            if not bad:
                interval = 2 * relative(stamp[3], seed) + close_half if mode else cycles(stamp)
            age = [2 * relative(stamp[2], hi) + (phase & 1),
                   2 * relative(stamp[2], lo) + (phase & 1) + 1]
        rows.append(dict(index=i, visit=visit, offset=offset, phase=phase, mode=mode, cold=cold, flags=bad,
                         origin=origin, stamp=stamp, edge=[lo, hi], age=age, ri=[ri_before, ri_after],
                         seed=seed, prime=observed_prime, marker=marker, vi=vi, done=done,
                         before_tags=w[22:26], after_tags=w[26:30], interval=interval))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                runner=runner, body=body, target=target, donor=donor, prime=prime,
                count=[count0, count1], compare=[compare0, compare1], cause=[cause0, cause1],
                busy=[busy0, busy1], mailbox=mailbox, rows=rows)


def pairs(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if r["done"] and not r["flags"]:
            groups[r["visit"], r["offset"], r["phase"]][r["mode"], r["cold"]] = r
    for (visit, offset, phase), group in sorted(groups.items()):
        if len(group) != 2 * len(MODES):
            continue
        lo = max(r["age"][0] for r in group.values())
        hi = min(r["age"][1] for r in group.values())
        clocks = [[group[mode, cold]["interval"] for cold in range(2)] for mode in range(len(MODES))]
        penalty = [cold - warm for warm, cold in clocks]
        yield dict(visit=visit, offset=offset, phase=phase, matched=lo <= hi, age=[lo, hi],
                   clocks=clocks, penalty=penalty, before_reset=[penalty[0] - q for q in penalty[1:]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        groups = list(pairs(p))
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"YRF1 /{p['profile']:#x} {p['complete']}/{p['expected']} visits, "
              f"flags {p['flags']:#x}, guest {result}")
        for r in groups:
            print("visit", r["visit"], "offset", r["offset"], "phase", r["phase"], "BANK", r["age"],
                  "warm/cold", r["clocks"], "penalty", r["penalty"], "before reset", r["before_reset"])
        if args.json:
            args.json.write_text(json.dumps(dict(packet=p, pairs=groups), indent=2) + "\n")
        if args.check and (p["flags"] or len(groups) * 2 * len(MODES) != p["expected"] or
                           not all(r["matched"] for r in groups) or
                           (result and (result[0] not in (1, 8) or not result[2] <= result[1] <= result[3]))):
            raise ValueError("YRF1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
