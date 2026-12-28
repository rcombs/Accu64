#!/usr/bin/env python3
"""Decode DRO1 first-read apertures and matched posting contrasts."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_rdp_first_command_rewrite import DEVICES, ROW as RFC_ROW, delta, snapshot
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_first_command_rewrite import DEVICES, ROW as RFC_ROW, delta, snapshot
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s13I")
PREFIX = struct.Struct(">7I")
ID = 2492
RI, DISJOINT, EMPTY, DRAINED = 1, 2, 4, 8
GAPS = ((0, 32), (0, 8, 16, 32))
SCOUT_GAPS = ((0, 36), (0, 6, 18, 36))


def cpu_row(w, gap, guards):
    visit, phase, bank, route, errors = w[:5]
    baseline = route & DRAINED
    origin = w[32]
    first = snapshot(w[33:40], origin)
    first["value"] = first.pop("current")
    first["read_close"] = first.pop("current_close")
    first["read_age"] = first.pop("current_age")
    return dict(
        visit=visit, phase=phase, bank=bank, route=route, gap=gap, flags=errors,
        range="drained" if baseline else "empty" if route & EMPTY else "real",
        store="none" if baseline else "disjoint" if route & DISJOINT else "edit",
        observer="RI" if route & RI else "CURRENT",
        before=dict(zip(DEVICES, w[5:15], strict=True)), after=dict(zip(DEVICES, w[15:25], strict=True)),
        anchor=w[25:29], stamps=w[29:33], issued=delta(first["open"], origin),
        bank_age=[delta(origin,w[26]),delta(origin,w[25])],
        first=first, duration=delta(first["read_close"], first["open"]),
        through_read=delta(first["read_close"], origin), held=snapshot(w[40:47], origin),
        thaw=w[47:49], irq=w[49:53], done=w[53], entry=w[54:58], backing=w[58:62],
        terminal=dict(zip(("open", "current", "status", "start", "end", "close"), w[62:68], strict=True)),
        ack=w[68], scratch_before=guards[:3], scratch_after=guards[3:],
    )


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "DRO1"):
            raise ValueError("Expected a published DRO1 mailbox")
    (magic, version, full, count, expected, stride, flags, command, code,
     start_pc, edit_pc, freeze_pc, read_pc, scratch) = HEADER.unpack_from(raw)
    if (magic != b"DRO1" or version not in (1, 2) or stride != PREFIX.size + RFC_ROW.size or full not in (0, 1)
            or count > expected or len(raw) != HEADER.size + count * stride
            or (mailbox is not None and full != mailbox["parameter"])):
        raise ValueError("Invalid DRO1 capture layout")
    gaps = (SCOUT_GAPS if version == 1 else GAPS)[full]
    cases = len(gaps) * 8 + 2
    per_pass = (6 if full else 2) * cases * 2
    if expected != per_pass * (2 if full else 1):
        raise ValueError("Unexpected sweep length")
    if (edit_pc - start_pc, freeze_pc - start_pc, read_pc - start_pc, scratch - command) != (8, 12, 20, 64):
        raise ValueError("The fixed store, load or scratch layout moved")
    rows = []
    for i in range(count):
        offset = HEADER.size + i * stride
        gap, *guards = PREFIX.unpack_from(raw, offset)
        w = RFC_ROW.unpack_from(raw, offset + PREFIX.size)
        visit, phase, bank, route, errors = w[:5]
        cell = i if i < per_pass else expected - i - 1
        arm = cell // 2 % cases
        baseline = arm >= cases - 2
        want = (i // per_pass, cell // (2 * cases) * (1 if full else 3),
                (cell & 1) ^ ((cell // 2) & 1), DRAINED | (arm & 1) if baseline else arm & 7,
                0 if baseline else gaps[arm // 8])
        if (visit, phase, bank, route, gap) != want:
            raise ValueError(f"Unexpected DRO1 visit {i}")
        rows.append(cpu_row(w, gap, guards))
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), version=version, full=full, count=count, expected=expected,
                flags=flags, command=command, scratch=scratch, code=code, start_pc=start_pc, edit_pc=edit_pc,
                freeze_pc=freeze_pc, read_pc=read_pc, rows=rows)


def pairs(packet):
    """Subtract controls within the same visit, CPU launch phase and BANK arm."""
    cells = {(r["visit"], r["phase"], r["bank"], r["gap"], r["route"]): r for r in packet["rows"]}
    result = []
    for key, row in cells.items():
        visit, phase, bank, gap, route = key
        if route & DRAINED:
            continue
        def difference(left, right):
            if left is None or right is None or left["flags"] or right["flags"]:
                return None
            return left["duration"] - right["duration"]
        dry = cells.get((visit, phase, bank, 0, DRAINED | (route & RI)))
        empty = cells.get((visit, phase, bank, gap, route | EMPTY))
        disjoint = cells.get((visit, phase, bank, gap, route | DISJOINT))
        ri = cells.get((visit, phase, bank, gap, route | RI))
        result.append(dict(
            visit=visit, phase=phase, bank=bank, gap=gap, route=route,
            above_drained=difference(row, dry),
            real_minus_empty=difference(row, empty) if not route & EMPTY else None,
            edit_minus_disjoint=difference(row, disjoint) if not route & DISJOINT else None,
            current_minus_ri=difference(row, ri) if not route & RI else None,
        ))
    return result


def distributions(packet):
    groups = {}
    for row in packet["rows"]:
        key = (row["gap"], row["range"], row["store"], row["observer"])
        group = groups.setdefault(key, {"duration": Counter(), "through": Counter(), "value": Counter()})
        group["duration"][row["duration"]] += 1
        group["through"][row["through_read"]] += 1
        group["value"][row["first"]["value"]] += 1
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"{packet['count']}/{packet['expected']} DRO1 visits, guest flags {packet['flags']:#x}")
    for key, group in sorted(distributions(packet).items()):
        print(*key, "issue-to-return", sorted(group["duration"].items()),
              "pre-store-to-return", sorted(group["through"].items()),
              "raw", [(hex(k), v) for k, v in sorted(group["value"].items())])
    for row in packet["rows"]:
        if row["flags"]:
            print("First flagged visit", row)
            break
    if args.json:
        args.json.write_text(json.dumps(packet | {"pairs": pairs(packet)}, indent=2) + "\n")
    return int(bool(packet["flags"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
