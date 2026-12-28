#!/usr/bin/env python3
"""Decode BST1 cold Stage 1 data turns and report matched signed Count contrasts."""

import argparse
from itertools import combinations
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">21I")
STATES = {1: Struct(">16I"), 2: Struct(">20I"), 3: Struct(">22I"), 4: Struct(">22I"), 5: Struct(">22I")}
ROW = Struct(">18I")
STATE_NAMES = ("count", "status", "ri_mode", "ri_config", "ri_select", "ri_refresh",
               "ri_latency", "vi", "sp", "sp_full", "sp_busy", "ai", "si", "pi", "dp", "mi",
               "dp_end", "dp_current", "dp_pipe", "dp_tmem", "dp_start", "dp_buf")
ROUTES = ("rdram", "dmem", "register")
RECIPROCAL = (0x34, 0x35)
FACTOR = (0x37, 0x38, 0x39, 0x3a)
ALIAS = (0x3d, 0x3e, 0x3f, 0x40)
PROFILES = (*RECIPROCAL, 0x36, *FACTOR, *ALIAS)
OPERATIONS = {1: "first-sw", 2: "lw", 4: "trailing-sw-pair"}
ALIAS_RELATIONS = ("same-word", "other-word-same-beat", "other-beat-same-row")
ALIAS_BASE = 0x001ff800


def elapsed(end, start):
    return (end - start) & 0xffffffff


def factor_shape(arm):
    if arm < 16:
        return arm & 7, 10 if arm >= 8 else 1, 0, False
    if arm < 20:
        return (3 if arm < 18 else 7), (10 if arm & 1 else 1), 1, False
    return (0, 1, 7)[(arm - 20) // 2], (10 if arm & 1 else 1), 0, True


def row(words, profile, release=None):
    arm, ri_before, ri_after, opening, completion, drain_open, drain_close, loaded, drained, mismatch = words[:10]
    stamp = dict(arm=arm, ri_before=ri_before, ri_after=ri_after, opening=opening, completion=completion,
                 drain_open=drain_open, drain_close=drain_close, loaded=loaded, drained=drained,
                 mismatch=mismatch, before=words[10:14], after=words[14:18],
                 count=dict(body=elapsed(completion, opening), before_drain=elapsed(drain_open, completion),
                            drain=elapsed(drain_close, drain_open), through_drain=elapsed(drain_close, opening)))
    if profile in ALIAS:
        relation, variant = divmod(arm, 8)
        gap, mask = divmod(variant, 4)
        lane = ALIAS.index(profile) // 2
        read = 2 + lane
        write = read ^ relation
        stamp["count"]["release_to_open"] = elapsed(opening, release)
        return dict(**stamp, route="rdram", mask=mask, groups=10, gap=gap, adjacent=False, release=release,
                    relation=ALIAS_RELATIONS[relation], lane=lane,
                    read_physical=ALIAS_BASE + 4 * read, store_physical=ALIAS_BASE + 4 * write,
                    drain_physical=ALIAS_BASE + 16, drain_operand="memory")
    if profile in FACTOR:
        mask, groups, gap, adjacent = factor_shape(arm)
        stamp["count"]["release_to_open"] = elapsed(opening, release)
        return dict(**stamp, route="rdram" if profile <= 0x38 else "dmem", mask=mask, groups=groups,
                    gap=gap, adjacent=adjacent, release=release, input_value=0x3956a7c8,
                    drain_operand="memory" if mask else "register")
    folds, route = divmod(arm, len(ROUTES))
    input_bits, form = divmod(folds, 4)
    length, gap = divmod(form, 2)
    return dict(**stamp, route=ROUTES[route], groups=(1, 10)[length], gap=gap, input_bits=input_bits * 32)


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


def factor_contrasts(rows):
    cases = {(r["groups"], r["gap"], r["adjacent"], r["mask"]): r for r in rows}
    values = []

    def measure(kind, terms, **detail):
        if any(case not in cases for case, _ in terms):
            return
        arm = cases[terms[0][0]]
        values.append(dict(kind=kind, groups=arm["groups"], **detail,
                           terms=[dict(arm=cases[case]["arm"], sign=sign) for case, sign in terms],
                           same_drain=len({cases[case]["drain_operand"] for case, _ in terms}) == 1,
                           count={k: sum(sign * cases[case]["count"][k] for case, sign in terms)
                                  for k in arm["count"]}))

    for groups in (1, 10):
        def base(mask):
            return (groups, 0, False, mask)

        for mask in range(8):
            for bit, name in OPERATIONS.items():
                if not mask & bit:
                    measure("marginal", [(base(mask | bit), 1), (base(mask), -1)],
                            operation=name, background_mask=mask)
            for a, b in combinations(OPERATIONS, 2):
                if not mask & (a | b):
                    measure("interaction", [(base(mask | a | b), 1), (base(mask | a), -1),
                                            (base(mask | b), -1), (base(mask), 1)],
                            operations=[OPERATIONS[a], OPERATIONS[b]], background_mask=mask)
        measure("three-way-interaction",
                [(base(mask), 1 if mask.bit_count() & 1 else -1) for mask in range(7, -1, -1)],
                operations=list(OPERATIONS.values()))
        for mask in (3, 7):
            measure("gap-minus-tight", [((groups, 1, False, mask), 1), (base(mask), -1)], mask=mask)
        for mask in (0, 1, 7):
            terms = [((groups, 0, True, mask), 1), (base(mask), -1)]
            measure("adjacent-minus-buffered", terms, mask=mask)
            if mask:
                measure("adjacent-minus-buffered-interaction",
                        terms + [((groups, 0, True, 0), -1), (base(0), 1)], mask=mask)
    for _, gap, adjacent, mask in sorted(case for case in cases if case[0] == 10):
        measure("ten-minus-one", [((10, gap, adjacent, mask), 1), ((1, gap, adjacent, mask), -1)],
                gap=gap, adjacent=adjacent, mask=mask)
    return values


def expected_visits(profile):
    if profile in FACTOR:
        return 26
    return 24 if profile in (*RECIPROCAL, *ALIAS) else 0


def alias_contrasts(rows):
    cases = {(r["relation"], r["gap"], r["mask"]): r for r in rows}
    values = []
    for relation in ALIAS_RELATIONS:
        for gap in (0, 1):
            cohort = [cases.get((relation, gap, mask)) for mask in range(4)]
            if any(case is None for case in cohort):
                continue
            for kind, signs in (
                ("sw-minus-sham", (-1, 1, 0, 0)),
                ("lw-minus-sham", (-1, 0, 1, 0)),
                ("both-minus-sham", (-1, 0, 0, 1)),
                ("interaction", (1, -1, -1, 1)),
            ):
                terms = [(r, sign) for r, sign in zip(cohort, signs, strict=True) if sign]
                values.append(dict(kind=kind, relation=relation, gap=gap, lane=cohort[0]["lane"],
                                   terms=[dict(arm=r["arm"], sign=sign) for r, sign in terms],
                                   count={key: sum(sign * r["count"][key] for r, sign in terms)
                                          for key in cohort[0]["count"]}))
    return values


def decode(data):
    mailbox = None
    if not data.startswith(b"BST1"):
        mailbox, data = decode_mailbox(data)

    magic, version, profile, flags, visits, size, pc, code_bytes, installed, *rest = HEADER.unpack_from(data)
    valid_versions = (5,) if profile in ALIAS else (4,) if profile in FACTOR else (1, 2, 3)
    if (magic != 0x42535431 or profile not in PROFILES or version not in valid_versions or
            visits > expected_visits(profile)):
        raise ValueError("invalid BST1 header")
    state = STATES[version]
    offset = HEADER.size + 2 * state.size
    rows_end = offset + visits * ROW.size
    has_release = profile in (*FACTOR, *ALIAS)
    if len(data) != rows_end + (4 * visits if has_release else 0):
        raise ValueError("invalid BST1 length")
    if mailbox is not None and (mailbox["id"], mailbox["parameter"]) != (1355, profile):
        raise ValueError("mailbox and BST1 selection differ")
    before, after = (dict(zip(STATE_NAMES[:state.size // 4], state.unpack_from(data, HEADER.size + i * state.size),
                              strict=True))
                     for i in range(2))
    releases = Struct(f">{visits}I").unpack_from(data, rows_end) if has_release else [None] * visits
    rows = []
    for i, release in enumerate(releases):
        words = ROW.unpack_from(data, offset + i * ROW.size)
        if profile in ALIAS:
            arm = expected_visits(profile) - 1 - i if ALIAS.index(profile) % 2 else i
            if words[0] != arm:
                raise ValueError("unexpected BST1 word-alias visit order")
        rows.append(row(words, profile, release))
    measure = alias_contrasts if profile in ALIAS else factor_contrasts if profile in FACTOR else contrast
    return dict(version=version, profile=profile, flags=flags, visits=visits, memory_size=size,
                code_pc=pc, code_bytes=code_bytes,
                target_words=dict(rdram=0xa01ff804, dmem=pc + code_bytes + 4),
                installed=installed, mode=rest[:4], installed_after=rest[4], mode_after=rest[5:9],
                enable_before=rest[9], enable_value=rest[10], enable_after=rest[11],
                before=before, after=after, experiment_count=elapsed(after["count"], before["count"]),
                rows=rows, signed=measure(rows), mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+", help="BST1 raw payloads or complete mailboxes")
    args = parser.parse_args()
    reports = [decode(path.read_bytes()) for path in args.packets]
    print(json.dumps(reports[0] if len(reports) == 1 else reports, indent=2))
    return int(any(r["flags"] or r["visits"] != expected_visits(r["profile"])
                   or (r["mailbox"] and r["mailbox"]["result"][:3] != [1, 0, 0]) for r in reports))


if __name__ == "__main__":
    raise SystemExit(main())
