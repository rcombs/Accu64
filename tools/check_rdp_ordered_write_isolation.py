#!/usr/bin/env python3
"""Decode DRO3 real/empty ordered reads and matched write controls."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_rdp_ordered_read_drain import DISJOINT, EMPTY, ID, PREFIX, RFC_ROW, RI, cpu_row
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_ordered_read_drain import DISJOINT, EMPTY, ID, PREFIX, RFC_ROW, RI, cpu_row
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s14I")
GUARDS = {1: Struct(">6I"), 2: Struct(">8I"), 3: Struct(">9I"), 4: Struct(">9I")}
NO_EDIT, NO_FREEZE, ALT, SHIFT, SAFE_NOP, PRE_FROZEN = 64, 128, 256, 512, 1024, 2048
OLD_ROUTES = (NO_EDIT, NO_EDIT | NO_FREEZE, 0, NO_FREEZE, ALT, ALT | NO_FREEZE,
              SHIFT, SHIFT | NO_FREEZE, ALT | SHIFT, ALT | SHIFT | NO_FREEZE)
ROUTES = (NO_EDIT, 0, ALT, SHIFT, ALT | SHIFT)
FREEZE_STATES = (0, PRE_FROZEN, PRE_FROZEN | NO_FREEZE)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 4, 0, "DRO3"):
            raise ValueError("Expected a published #2492/4 mailbox")
    (magic, version, count, expected, stride, flags, command, code,
     start, edit, freeze, read, scratch, alternate, shift) = HEADER.unpack_from(raw)
    routes = ROUTES if version >= 3 else OLD_ROUTES
    short = 3 if version >= 3 else 6
    edits = short + len(routes)
    cases = edits * len(FREEZE_STATES) if version >= 3 else edits
    per_bank = 5 * edits if version >= 4 else 2 * cases
    per_pass = 2 * per_bank
    if (magic != b"DRO3" or version not in GUARDS or expected != 2 * per_pass or
            stride != PREFIX.size + RFC_ROW.size + GUARDS[version].size):
        raise ValueError("Invalid DRO3 layout")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Invalid DRO3 progress")
    if (edit - start, freeze - start, read - start, scratch - command, alternate - command, shift) != (8, 12, 20, 64, 0x840, 2):
        raise ValueError("The fixed DRO3 placements moved")
    rows = []
    for i in range(count):
        offset = HEADER.size + i * stride
        gap, *guards = PREFIX.unpack_from(raw, offset)
        w = RFC_ROW.unpack_from(raw, offset + PREFIX.size)
        alt = GUARDS[version].unpack_from(raw, offset + PREFIX.size + RFC_ROW.size)
        order = i // per_pass
        cell = expected - 1 - i if order else i
        bank, arm = divmod(cell, per_bank)
        if version >= 4 and arm >= 4 * edits:
            state, shape, empty = 2, arm - 4 * edits, True
        else:
            arm, empty = divmod(arm, 2)
            state, shape = divmod(arm, edits)
        long = shape >= short
        route = RI | DISJOINT | (EMPTY if empty else 0) | routes[shape - short if long else shape]
        if version >= 2:
            route |= SAFE_NOP
        if version >= 3:
            route |= FREEZE_STATES[state]
        if (*w[:4], gap) != (order, 0, bank, route, 32 if long else 0):
            raise ValueError(f"Unexpected DRO3 visit {i}")
        row = cpu_row(w, gap, guards)
        if version == 2:
            first = row["first"]
            first["post_read_freeze_age"] = first.pop("status_age")
            first["post_read_freeze_close"] = first.pop("status_close")
            del first["status"]
        rows.append(dict(row, store="sham" if route & NO_EDIT else "alternate-page" if route & ALT else "same-page",
                         freeze=not route & NO_FREEZE, pre_frozen=bool(route & PRE_FROZEN), shifted=bool(route & SHIFT),
                         store_physical=None if route & NO_EDIT else alternate if route & ALT else scratch,
                         store_pc=edit - 4 * gap + (4 * shift if route & SHIFT else 0),
                         freeze_pc=freeze - 4 * gap,
                         alternate_before=alt[:3], alternate_after=alt[3:6], command_lookahead_guard=alt[6:8],
                         initial_status=alt[8] if version >= 3 else None))
    return dict(mailbox=mailbox, version=version, count=count, expected=expected, flags=flags, command=command, code=code,
                start_pc=start, edit_pc=edit, freeze_pc=freeze, read_pc=read, scratch=scratch,
                alternate=alternate, shift=shift, rows=rows)


def pairs(packet):
    cells = {(r["visit"], r["phase"], r["bank"], r["gap"], r["route"]): r
             for r in packet["rows"] if not r["flags"]}
    for key, row in cells.items():
        order, phase, bank, gap, route = key
        alternatives = {}
        if not route & EMPTY:
            alternatives["real_minus_empty"] = route | EMPTY
        if not route & NO_EDIT:
            alternatives["write_minus_sham"] = (route & ~(ALT | SHIFT)) | NO_EDIT
        if not route & NO_FREEZE:
            alternatives["freeze_minus_sham"] = route | NO_FREEZE
            if route & PRE_FROZEN:
                alternatives["pre_frozen_minus_idle"] = route & ~PRE_FROZEN
        if route & ALT:
            alternatives["alternate_minus_same_page"] = route & ~ALT
        if route & SHIFT:
            alternatives["shifted_minus_adjacent"] = route & ~SHIFT
        for kind, peer in alternatives.items():
            control = cells.get((order, phase, bank, gap, peer))
            if control is None:
                continue
            out = dict(kind=kind, visit=order, phase=phase, bank=bank, gap=gap, route=route,
                       store=row["store"], freeze=row["freeze"], pre_frozen=row["pre_frozen"],
                       shifted=row["shifted"], range=row["range"],
                       through_read=row["through_read"] - control["through_read"],
                       from_open=row["duration"] - control["duration"])
            if kind != "real_minus_empty" and not route & EMPTY:
                empty = cells.get((order, phase, bank, gap, route | EMPTY))
                empty_control = cells.get((order, phase, bank, gap, peer | EMPTY))
                if empty is not None and empty_control is not None:
                    out["change_in_real_minus_empty"] = out["through_read"] - (
                        empty["through_read"] - empty_control["through_read"])
            yield out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet | {"pairs": list(pairs(packet))}, indent=2))
    return bool(packet["flags"] or packet["count"] != packet["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
