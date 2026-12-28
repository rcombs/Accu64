#!/usr/bin/env python3
"""Decode DRO4 placement pairs and independent edit/FREEZE contrasts."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_rdp_ordered_read_drain import DISJOINT, EMPTY, ID, PREFIX, RFC_ROW, RI, cpu_row, delta
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_ordered_read_drain import DISJOINT, EMPTY, ID, PREFIX, RFC_ROW, RI, cpu_row, delta
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s14I")
GUARDS = Struct(">9I")
EXTRA = Struct(">20I")
NO_EDIT, ALT, SAFE_NOP, PRE_FROZEN, REMOTE = 64, 256, 1024, 2048, 4096
ARMS = (
    ("sham", 2, 3), ("same-page", 2, 3), ("adjacent-page", 2, 3),
    ("other-bank", 2, 3), ("other-device", 2, 3),
    ("same-page", 4, 3), ("same-page", 6, 3),
    ("sham", 2, 5), ("same-page", 2, 5), ("same-page", 4, 5),
)
PLACEMENT = {"sham": NO_EDIT, "same-page": 0, "adjacent-page": ALT,
             "other-bank": REMOTE, "other-device": REMOTE}
PER_PASS = 8 * len(ARMS)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 5, 0, "DRO4"):
            raise ValueError("Expected a published #2492/5 mailbox")
    (magic, version, count, expected, stride, flags, command, code, start,
     read, scratch, alternate, bank, device, gap) = HEADER.unpack_from(raw)
    if (magic, version, expected, stride) != (b"DRO4", 1, 2 * PER_PASS,
                                             PREFIX.size + RFC_ROW.size + GUARDS.size + EXTRA.size):
        raise ValueError("Invalid DRO4 layout")
    if count > expected or len(raw) != HEADER.size + count * stride:
        raise ValueError("Incomplete or oversized DRO4 record")
    if ((read - start, scratch - command, alternate - command, gap) != (148, 64, 0x840, 32) or
            scratch - bank != 0x100000 or device - scratch != 0x400000):
        raise ValueError("The planned CPU or RDRAM placements moved")
    addresses = dict(zip(PLACEMENT, (scratch, scratch, alternate, bank, device), strict=True))
    rows = []
    for i in range(count):
        offset = HEADER.size + i * stride
        row_gap, *guard = PREFIX.unpack_from(raw, offset)
        cpu = RFC_ROW.unpack_from(raw, offset + PREFIX.size)
        row_offset = offset + PREFIX.size + RFC_ROW.size
        old = GUARDS.unpack_from(raw, row_offset)
        (prime_open, prime_command, prime_edit, prime_close, arm, edit_pc, freeze_pc, address,
         *new) = EXTRA.unpack_from(raw, row_offset + GUARDS.size)
        order = i // PER_PASS
        cell = expected - 1 - i if order else i
        cohort, treatment = divmod(cell // 2, len(ARMS))
        placement, edit_slot, freeze_slot = ARMS[treatment]
        route = (RI | DISJOINT | SAFE_NOP | PLACEMENT[placement] |
                 (EMPTY if cell & 1 else 0) | (PRE_FROZEN if cohort & 1 else 0))
        if (*cpu[:4], row_gap, arm) != (order, 0, cohort // 2, route, gap, treatment):
            raise ValueError(f"Unexpected DRO4 visit {i}")
        if not cpu[4] and (edit_pc, freeze_pc, address) != (
            start + 4 * edit_slot, start + 4 * freeze_slot, addresses[placement]
        ):
            raise ValueError(f"Unexpected DRO4 placement in visit {i}")
        row = cpu_row(cpu, row_gap, guard)
        rows.append(dict(row, arm=arm, store=placement, edit_slot=edit_slot, freeze_slot=freeze_slot,
                         pre_frozen=bool(cohort & 1), initial_status=old[8],
                         address=address, edit_pc=edit_pc, freeze_pc=freeze_pc,
                         prime=dict(open=prime_open, command=prime_command, edit=prime_edit, close=prime_close,
                                    close_age=delta(prime_close, row["anchor"][1])),
                         guards=dict(alternate_before=old[:3], alternate_after=old[3:6],
                                     command_lookahead=old[6:8], bank_before=new[:3], bank_after=new[3:6],
                                     device_before=new[6:9], device_after=new[9:12])))
    return dict(mailbox=mailbox, count=count, expected=expected, flags=flags,
                command=command, code=code, start_pc=start, read_pc=read, gap=gap,
                addresses=addresses, rows=rows)


def pairs(packet):
    cells = {(r["visit"], r["phase"], r["bank"], r["pre_frozen"], r["arm"], r["range"]): r
             for r in packet["rows"] if not r["flags"]}
    for key, row in cells.items():
        if key[-1] != "real":
            continue
        empty = cells.get(key[:-1] + ("empty",))
        if empty is not None:
            yield {k: row[k] for k in ("visit", "phase", "bank", "pre_frozen", "arm", "store", "edit_slot",
                                       "freeze_slot", "address")} | dict(
                real=row["through_read"], empty=empty["through_read"],
                real_minus_empty=row["through_read"] - empty["through_read"],
                opening_delta=row["issued"] - empty["issued"],
                prime_close_age=[row["prime"]["close_age"], empty["prime"]["close_age"]],
            )


CONTRASTS = (
    ("adjacent-page-minus-same-page", ((2, 1), (1, -1))),
    ("other-bank-minus-same-page", ((3, 1), (1, -1))),
    ("other-device-minus-same-page", ((4, 1), (1, -1))),
    ("edit-slot-4-minus-2-at-freeze-3", ((5, 1), (1, -1))),
    ("edit-slot-6-minus-4-at-freeze-3", ((6, 1), (5, -1))),
    ("freeze-slot-5-minus-3-with-sham", ((7, 1), (0, -1))),
    ("freeze-slot-5-minus-3-at-edit-2", ((8, 1), (1, -1))),
    ("freeze-slot-5-minus-3-at-edit-4", ((9, 1), (5, -1))),
    ("freeze-shift-by-edit-slot-interaction", ((9, 1), (5, -1), (8, -1), (1, 1))),
)


def contrasts(packet):
    cohorts = {}
    for pair in pairs(packet):
        key = tuple(pair[k] for k in ("visit", "phase", "bank", "pre_frozen"))
        cohorts.setdefault(key, {})[pair["arm"]] = pair["real_minus_empty"]
    for (order, phase, bank, pre_frozen), values in cohorts.items():
        for kind, terms in CONTRASTS:
            if all(arm in values for arm, _ in terms):
                yield dict(visit=order, phase=phase, bank=bank, pre_frozen=pre_frozen, kind=kind,
                           count=sum(values[arm] * sign for arm, sign in terms))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet | {"pairs": list(pairs(packet)), "contrasts": list(contrasts(packet))}, indent=2))
    return bool(packet["flags"] or packet["count"] != packet["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
