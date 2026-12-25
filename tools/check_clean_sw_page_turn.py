"""Decode #2419 CSP1 and compare the page controls at matched openings."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s16I")
ROW = Struct(">32I")
PRIMERS = ("demand read", "other read", "other write")
STATES = ("hit", "clean", "dirty")


def schedule(profile):
    cells = tuple(product(range(len(PRIMERS)), range(3 if profile == 3 else 6), range(len(STATES))))
    for visit in range(1 if profile == 3 else 2):
        reverse = bool(visit) != (profile == 2)
        for primer, phase, state in reversed(cells) if reverse else cells:
            yield visit, primer, phase, state


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2419, 0, "CSP1"):
            raise ValueError("Expected the #2419 CSP1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CSP1 header")
    (magic, version, profile, expected, complete, flags, elapsed, origin, code, body,
     target, donor, primer0, primer1, remote, busy0, busy1) = HEADER.unpack_from(data)
    plan = tuple(schedule(profile))
    if (magic != b"CSP1" or version not in (1, 2) or profile not in (1, 2, 3) or
            expected != len(plan) or complete > expected or len(data) != HEADER.size + complete * ROW.size or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect CSP1 layout or selection")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, primer, phase, state, bad, measured, done = w[:7]
        if (visit, primer, phase, state) != plan[index]:
            raise ValueError(f"Unexpected CSP1 visit at row {index}")
        stamps = w[7:13]
        age = None
        if done:
            if not bad and (measured != cycles(stamps) or launch_phase(stamps[:3], origin) != phase):
                raise ValueError(f"Inconsistent CSP1 timing at row {index}")
            age = [2 * relative(stamps[2], w[15]) + (phase & 1),
                   2 * relative(stamps[2], w[14]) + (phase & 1) + 1]
        rows.append(dict(index=index, visit=visit, primer=primer, phase=phase, state=state, bad=bad,
                         cycles=measured, done=done, stamp=stamps, ordered=w[13], edge=w[14:16], age=age,
                         ri=w[16:18], witness=w[18:20], drain=w[20], control=w[21], tags=w[22:24],
                         i_tags=w[24:28], before=w[28:30], after=w[30:32]))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                elapsed=elapsed, origin=origin, code=code, body=body, target=target, donor=donor,
                prime=[primer0, primer1, remote], busy=[busy0, busy1], rows=rows, mailbox=mailbox)


def contrasts(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if r["done"] and not r["bad"]:
            groups[r["visit"], r["phase"]][r["primer"], r["state"]] = r
    for (visit, phase), group in sorted(groups.items()):
        if len(group) != len(PRIMERS) * len(STATES):
            continue
        lo = max(r["age"][0] for r in group.values())
        hi = min(r["age"][1] for r in group.values())
        values = [[group[p, s]["cycles"] for s in range(len(STATES))] for p in range(len(PRIMERS))]
        misses = [[c - h, d - h] for h, c, d in values]
        yield dict(visit=visit, phase=phase, matched=lo <= hi, age=[lo, hi], clocks=values, excess=misses,
                   turn=[[a - b for a, b in zip(arm, misses[0])] for arm in misses[1:]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    pairs = list(contrasts(packet))
    result = packet["mailbox"] and packet["mailbox"]["result"]
    print(f"CSP1 /{packet['profile']} {packet['complete']}/{packet['expected']}, "
          f"flags {packet['flags']:#x}, guest {result}, Count {packet['elapsed']}")
    print(f"SW {packet['body']:#010x}, close {packet['body'] + 4:#010x}")
    for p in pairs:
        print("order", p["visit"], "phase", p["phase"], "BANK age", p["age"], "hit/clean/dirty", p["clocks"],
              "clean/dirty turns", p["turn"])
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, pairs=pairs), indent=2) + "\n")
    if args.check and (packet["flags"] or len(pairs) * len(PRIMERS) * len(STATES) != packet["expected"] or
                       not all(p["matched"] for p in pairs) or
                       (result and (result[0] not in (1, 8) or not result[2] <= result[1] <= result[3]))):
        parser.exit(1, "CSP1 qualification failed\n")


if __name__ == "__main__":
    main()
