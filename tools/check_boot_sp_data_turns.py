#!/usr/bin/env python3
"""Decode BST1 cold Stage 1 data turns and report matched signed Count contrasts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">21I")
STATES = {1: Struct(">16I"), 2: Struct(">20I"), 3: Struct(">22I")}
ROW = Struct(">18I")
STATE_NAMES = ("count", "status", "ri_mode", "ri_config", "ri_select", "ri_refresh",
               "ri_latency", "vi", "sp", "sp_full", "sp_busy", "ai", "si", "pi", "dp", "mi",
               "dp_end", "dp_current", "dp_pipe", "dp_tmem", "dp_start", "dp_buf")
ROUTES = ("rdram", "dmem", "register")
RECIPROCAL = (0x34, 0x35)
PROFILES = (*RECIPROCAL, 0x36)


def elapsed(end, start):
    return (end - start) & 0xffffffff


def row(words):
    arm, ri_before, ri_after, opening, completion, drain_open, drain_close, loaded, drained, mismatch = words[:10]
    folds, route = divmod(arm, len(ROUTES))
    input_bits, form = divmod(folds, 4)
    length, gap = divmod(form, 2)
    return dict(arm=arm, route=ROUTES[route], groups=(1, 10)[length], gap=gap, input_bits=input_bits * 32,
                ri_before=ri_before, ri_after=ri_after, opening=opening, completion=completion,
                drain_open=drain_open, drain_close=drain_close, loaded=loaded, drained=drained,
                mismatch=mismatch, before=words[10:14], after=words[14:18],
                count=dict(body=elapsed(completion, opening),
                           before_drain=elapsed(drain_open, completion),
                           drain=elapsed(drain_close, drain_open),
                           through_drain=elapsed(drain_close, opening)))


def contrast(rows):
    by_arm = {(r["input_bits"], r["groups"], r["gap"], r["route"]): r["count"] for r in rows}
    values = []
    for treatment, treatment_count in by_arm.items():
        bits, groups, gap, route = treatment
        controls = [(gap, other) for other in ROUTES[ROUTES.index(route) + 1:]]
        if gap:
            controls.append((0, route))
        for control_gap, control_route in controls:
            control = (bits, groups, control_gap, control_route)
            if control in by_arm:
                values.append(dict(treatment=treatment, control=control,
                                   count={k: v - by_arm[control][k] for k, v in treatment_count.items()}))
    return values


def decode(data):
    mailbox = None
    if not data.startswith(b"BST1"):
        mailbox, data = decode_mailbox(data)

    magic, version, profile, flags, visits, size, pc, code_bytes, installed, *rest = HEADER.unpack_from(data)
    if magic != 0x42535431 or version not in STATES or profile not in PROFILES or visits > 24:
        raise ValueError("invalid BST1 header")
    state = STATES[version]
    offset = HEADER.size + 2 * state.size
    if len(data) != offset + visits * ROW.size:
        raise ValueError("invalid BST1 length")
    if mailbox is not None and (mailbox["id"], mailbox["parameter"]) != (1355, profile):
        raise ValueError("mailbox and BST1 selection differ")
    before, after = (dict(zip(STATE_NAMES[:state.size // 4], state.unpack_from(data, HEADER.size + i * state.size),
                              strict=True))
                     for i in range(2))
    rows = [row(ROW.unpack_from(data, offset + i * ROW.size)) for i in range(visits)]
    return dict(version=version, profile=profile, flags=flags, visits=visits, memory_size=size,
                code_pc=pc, code_bytes=code_bytes,
                target_words=dict(rdram=0xa01ff804, dmem=pc + code_bytes + 4),
                installed=installed, mode=rest[:4], installed_after=rest[4], mode_after=rest[5:9],
                enable_before=rest[9], enable_value=rest[10], enable_after=rest[11],
                before=before, after=after, experiment_count=elapsed(after["count"], before["count"]),
                rows=rows, signed=contrast(rows), mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+", help="BST1 raw payloads or complete mailboxes")
    args = parser.parse_args()
    reports = [decode(path.read_bytes()) for path in args.packets]
    print(json.dumps(reports[0] if len(reports) == 1 else reports, indent=2))
    return int(any(r["flags"] or r["visits"] != (24 if r["profile"] in RECIPROCAL else 0)
                   or (r["mailbox"] and r["mailbox"]["result"][:3] != [1, 0, 0]) for r in reports))


if __name__ == "__main__":
    raise SystemExit(main())
