#!/usr/bin/env python3
"""Decode CAR1 cold absent-read and local predecessor diagnostics."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .check_boot_sp_data_turns import STATE_NAMES, elapsed
    from .scope_mailbox import decode as decode_mailbox
else:
    from check_boot_sp_data_turns import STATE_NAMES, elapsed
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">34I")
BST_STATE = Struct(">22I")
INVENTORY = Struct(">12I")
ROW = Struct(">24I")
PROFILES = (0x3b, 0x3c)
ROUTES = ("absent", "installed", "dmem", "register")
PREDECESSORS = ("register", "dmem-sw")
SELECTORS = (0xa3f00000, 0xa3f00800, 0xa3f01000, 0xa3f01800, 0xa3f02000, 0xa3f02800, 0xa3f7fc00)


def decode_inventory(words):
    return dict(mi_version=words[0], mi_mode=words[1], absent=words[9:12],
                types={f"0x{a:08x}": v for a, v in zip(SELECTORS, words[2:9], strict=True)})


def decode_row(words, expected_arm):
    arm, release, ri_before, ri_after = words[:4]
    opening, complete, drain_open, drain_close, loaded, drained, mismatch, store_address = words[4:12]
    if arm != expected_arm:
        raise ValueError("CAR1 arm order differs from the selector")
    cohort, route = divmod(arm, len(ROUTES))
    groups, predecessor = divmod(cohort, len(PREDECESSORS))
    return dict(arm=arm, route=ROUTES[route], groups=(1, 10)[groups], predecessor=PREDECESSORS[predecessor],
                release=release, opening=opening, complete=complete, drain_open=drain_open,
                drain_close=drain_close, loaded=loaded, drained=drained, mismatch=mismatch,
                store_address=store_address, ri_before=ri_before, ri_after=ri_after,
                local_before=words[12:16], local_after=words[16:20], installed_after=words[20:24],
                count=dict(release_to_open=elapsed(opening, release), body=elapsed(complete, opening),
                           before_drain=elapsed(drain_open, complete), drain=elapsed(drain_close, drain_open),
                           through_drain=elapsed(drain_close, opening)))


def signed_contrasts(rows):
    by_arm = {(r["groups"], r["predecessor"], r["route"]): r for r in rows}
    values = []

    def measure(kind, terms):
        if any(case not in by_arm for case, _ in terms):
            return
        first = by_arm[terms[0][0]]
        values.append(dict(kind=kind, groups=first["groups"], predecessor=first["predecessor"],
                           route=first["route"],
                           terms=[dict(arm=by_arm[case]["arm"], sign=sign) for case, sign in terms],
                           count={k: sum(sign * by_arm[case]["count"][k] for case, sign in terms)
                                  for k in first["count"]}))

    for groups in (1, 10):
        for before in PREDECESSORS:
            for route in ROUTES[:-1]:
                measure("route-minus-sham", [((groups, before, route), 1), ((groups, before, "register"), -1)])
            for peer in ("dmem", "installed"):
                measure(f"absent-minus-{peer}", [((groups, before, "absent"), 1), ((groups, before, peer), -1)])
        for route in ROUTES:
            terms = [((groups, "dmem-sw", route), 1), ((groups, "register", route), -1)]
            measure("store-minus-register-predecessor", terms)
            if route != "register":
                measure("store-load-interaction",
                        terms + [((groups, "dmem-sw", "register"), -1), ((groups, "register", "register"), 1)])
        measure("absent-local-interaction",
                [((groups, "dmem-sw", "absent"), 1), ((groups, "dmem-sw", "dmem"), -1),
                 ((groups, "register", "absent"), -1), ((groups, "register", "dmem"), 1)])
    return values


def decode(data):
    mailbox = None
    if not data.startswith(b"CAR1"):
        mailbox, data = decode_mailbox(data)
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, visits, size, pc, code_bytes = h[:8]
    if (magic, version) != (0x43415231, 1) or profile not in PROFILES or visits > 16:
        raise ValueError("invalid CAR1 header")
    opening = HEADER.size + 2 * BST_STATE.size
    offset = opening + 2 * INVENTORY.size
    if len(data) != offset + visits * ROW.size:
        raise ValueError("invalid CAR1 length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (1355, profile):
        raise ValueError("mailbox and CAR1 selectors differ")
    before, after = (dict(zip(STATE_NAMES, BST_STATE.unpack_from(data, HEADER.size + i * BST_STATE.size), strict=True))
                     for i in range(2))
    rows = [decode_row(words, i if profile == PROFILES[0] else 15 - i)
            for i, words in enumerate(ROW.iter_unpack(data[offset:]))]
    return dict(profile=profile, flags=flags, visits=visits, memory_size=size, code_pc=pc, code_bytes=code_bytes,
                installed=h[8], installed_after=h[9], enable_before=h[10], enable_value=h[11],
                enable_after=h[12], refresh_restored=h[13], absent_address=h[14], installed_address=h[15],
                store_address=h[16], local_address=h[17], mode=h[18:22], mode_after=h[22:26],
                original=h[26:30], restored=h[30:34], before=before, after=after,
                opening=decode_inventory(INVENTORY.unpack_from(data, opening)),
                closing=decode_inventory(INVENTORY.unpack_from(data, opening + INVENTORY.size)),
                rows=rows, signed=signed_contrasts(rows), mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    reports = [decode(p.read_bytes()) for p in args.packets]
    print(json.dumps(reports[0] if len(reports) == 1 else reports, indent=2))
    return int(any(r["flags"] or r["visits"] != 16 or
                   (r["mailbox"] and r["mailbox"]["result"][:3] != [1, 0, 0]) for r in reports))


if __name__ == "__main__":
    raise SystemExit(main())
