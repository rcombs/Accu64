#!/usr/bin/env python3
"""Decode DSC1's stopped-VI dirty store and sequential refill scope."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">65I")
ROW = Struct(">42I")
PHASE_META = Struct(">2I")
STATES = ("idle", "hit", "local-victim", "other-bank-victim")
PAGES = ("instruction", "victim")
SCHEDULE = [(lead, phase, gap, state, cold, prime, witness)
            for lead, phase in ((384, 0), (1024, 3)) for gap in (1, 2, 3, 65)
            for state in range(len(STATES)) for cold in (0, 1) for prime in (0, 1) for witness in (0, 1)]
PHASE_SCHEDULE = [(384, phase, gap, state, cold, device, witness)
                  for gap in (2, 3) for phase in range(6) for device in (0, 1)
                  for state in range(1, len(STATES)) for cold in (0, 1) for witness in (0, 1)]


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2452, "SDO1")
                or mailbox["parameter"] not in (2, 3, 5)):
            raise ValueError("Expected a #2452 SDO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SDO1 header")
    words = HEADER.unpack_from(raw)
    keys = "magic version count expected stride flags elapsed code body follower local remote incoming".split()
    p = dict(zip(keys, words[:len(keys)], strict=True), prime=words[13:17], witness=words[17:19],
             ri_entry=words[19], ri_exit=words[20])
    phased = p["version"] == 2
    schedule = PHASE_SCHEDULE if phased else SCHEDULE
    rows_end = HEADER.size + p["count"] * ROW.size
    if (p["magic"] != 0x53444f31 or p["version"] not in (1, 2) or p["stride"] != ROW.size
            or p["expected"] != 2 * len(schedule) or p["count"] > p["expected"]
            or len(raw) != rows_end + (PHASE_META.size if phased else 0)
            or (mailbox and phased != (mailbox["parameter"] == 5))):
        raise ValueError("Unexpected SDO1 layout or length")
    if phased:
        p["phase_origin"], p["sibling_incoming"] = PHASE_META.unpack_from(raw, rows_end)
    video_keys = "control origin width h_start v_start h_sync v_sync leap x_scale y_scale busy".split()
    for index, name in enumerate(("saved", "quiet", "settled", "restored")):
        start = 21 + index * len(video_keys)
        p[name] = dict(zip(video_keys, words[start:start + len(video_keys)], strict=True))
    if mailbox:
        p["parameter"] = mailbox["parameter"]
        p["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:rows_end])):
        visit, slot = divmod(index, len(schedule))
        if visit:
            slot = len(schedule) - 1 - slot
        lead, phase, gap, state, cold, prime, witness = schedule[slot]
        if w[:8] != (visit, lead, phase, gap, state, cold, prime, witness):
            raise ValueError(f"Unexpected SDO1 arm {index}")
        r = dict(visit=visit, lead=lead, phase=phase, gap=gap, state=STATES[state], cold=bool(cold),
                 prime=PAGES[0 if phased else prime], witness=PAGES[witness], flags=w[8], cycles=w[9], ri_after=w[10],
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
        if phased:
            incoming = p["incoming"] if prime else p["sibling_incoming"]
            half = delta(stamps[1], stamps[0]) - 1
            r.update(device="separate" if prime else "sibling", incoming=incoming,
                     opening_phase=(2 * (delta(stamps[2], p["phase_origin"]) % 3) + half) % 6)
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


def phase_contrasts(rows):
    cohorts = {}
    for row in rows:
        if row["flags"]:
            continue
        key = row["visit"], row["phase"], row["gap"]
        cohorts.setdefault(key, {})[row["device"], row["state"], row["cold"], row["witness"]] = row
    fields = ("cycles", "head_to_near", "near_to_follower", "consume_count", "row_count", "allocation_count")
    result = {"sibling_minus_separate": [], "local_minus_remote": [], "cold_minus_warm": [],
              "instruction_minus_victim_witness": []}
    for (visit, phase, gap), cohort in cohorts.items():
        for (device, state, cold, witness), arm in cohort.items():
            pairs = []
            if device == "sibling":
                pairs.append(("sibling_minus_separate", ("separate", state, cold, witness)))
            if state == "local-victim":
                pairs.append(("local_minus_remote", (device, "other-bank-victim", cold, witness)))
            if cold:
                pairs.append(("cold_minus_warm", (device, state, False, witness)))
            if witness == "instruction":
                pairs.append(("instruction_minus_victim_witness", (device, state, cold, "victim")))
            for name, key in pairs:
                other = cohort.get(key)
                if other is None:
                    continue
                lo = max(arm["opening_age"][0], other["opening_age"][0])
                hi = min(arm["opening_age"][1], other["opening_age"][1])
                item = dict(visit=visit, phase=phase, gap=gap, device=device, state=state,
                            cold=cold, witness=witness, opening=[lo, hi] if lo <= hi else None)
                item.update((field, arm[field] - other[field]) for field in fields)
                result[name].append(item)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing SDO1 capture")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    p["contrasts"] = phase_contrasts(p["rows"]) if p["version"] == 2 else contrasts(p["rows"])
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["flags"] or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
