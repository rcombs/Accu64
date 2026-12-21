#!/usr/bin/env python3
"""Decode DSC1's stopped-VI dirty store and sequential refill scope."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">65I")
ROW = Struct(">42I")
STATES = ("idle", "hit", "local-victim", "other-bank-victim")
PAGES = ("instruction", "victim")
SCHEDULE = [(lead, phase, gap, state, cold, prime, witness)
            for lead, phase in ((384, 0), (1024, 3)) for gap in (1, 2, 3, 65)
            for state in range(len(STATES)) for cold in (0, 1) for prime in (0, 1) for witness in (0, 1)]


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2452, "SDO1")
                or mailbox["parameter"] not in (2, 3)):
            raise ValueError("Expected the #2452 parameter 2 or 3 SDO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SDO1 header")
    words = HEADER.unpack_from(raw)
    keys = "magic version count expected stride flags elapsed code body follower local remote incoming".split()
    p = dict(zip(keys, words[:len(keys)], strict=True), prime=words[13:17], witness=words[17:19],
             ri_entry=words[19], ri_exit=words[20])
    if ((p["magic"], p["version"], p["expected"], p["stride"]) != (0x53444f31, 1, 2 * len(SCHEDULE), ROW.size)
            or p["count"] > p["expected"] or len(raw) != HEADER.size + p["count"] * ROW.size):
        raise ValueError("Unexpected SDO1 layout or length")
    video_keys = "control origin width h_start v_start h_sync v_sync leap x_scale y_scale busy".split()
    for index, name in enumerate(("saved", "quiet", "settled", "restored")):
        start = 21 + index * len(video_keys)
        p[name] = dict(zip(video_keys, words[start:start + len(video_keys)], strict=True))
    if mailbox:
        p["parameter"] = mailbox["parameter"]
        p["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, len(SCHEDULE))
        if visit:
            slot = len(SCHEDULE) - 1 - slot
        lead, phase, gap, state, cold, prime, witness = SCHEDULE[slot]
        if w[:8] != (visit, lead, phase, gap, state, cold, prime, witness):
            raise ValueError(f"Unexpected SDO1 arm {index}")
        r = dict(visit=visit, lead=lead, phase=phase, gap=gap, state=STATES[state], cold=bool(cold),
                 prime=PAGES[prime], witness=PAGES[witness], flags=w[8], cycles=w[9], ri_after=w[10],
                 errors=w[11], edge=w[12:14], ri=w[14:16], gate=w[16], prime_words=w[17:20],
                 data_pre=w[20], code_pre=w[21], stamps=w[22:28], backing=w[39:42])
        observations = ("head near use_close row_close alloc_close value row_value alloc_value marker "
                        "code_post data_post").split()
        r.update(zip(observations, w[28:39], strict=True))
        stamps = r["stamps"]
        r.update(opening_age=(delta(stamps[2], r["edge"][1]), delta(stamps[2], r["edge"][0])),
                 head_to_near=delta(r["near"], r["head"]), near_to_follower=delta(stamps[3], r["near"]),
                 consume_count=delta(r["use_close"], stamps[3]), row_count=delta(r["row_close"], r["use_close"]),
                 allocation_count=delta(r["alloc_close"], r["row_close"]))
        rows.append(r)
    p["rows"] = rows
    return p


def contrasts(rows):
    followers = {}
    witnesses = {}
    for row in rows:
        key = (row["visit"], row["lead"], row["gap"], row["state"], row["prime"])
        followers.setdefault((*key, row["witness"]), {})[row["cold"]] = row
        witnesses.setdefault((*key, row["cold"]), {})[row["witness"]] = row
    return {
        "cold_minus_warm": [
            dict(visit=visit, lead=lead, gap=gap, state=state, prime=prime, witness=witness,
                 cycles=group[True]["cycles"] - group[False]["cycles"],
                 row_count=group[True]["row_count"] - group[False]["row_count"])
            for (visit, lead, gap, state, prime, witness), group in followers.items() if len(group) == 2
        ],
        "instruction_minus_victim_witness": [
            dict(visit=visit, lead=lead, gap=gap, state=state, prime=prime, cold=cold,
                 count=group["instruction"]["row_count"] - group["victim"]["row_count"])
            for (visit, lead, gap, state, prime, cold), group in witnesses.items() if len(group) == 2
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing SDO1 capture")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    p["contrasts"] = contrasts(p["rows"])
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["flags"] or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
