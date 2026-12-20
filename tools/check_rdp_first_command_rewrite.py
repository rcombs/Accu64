#!/usr/bin/env python3
"""Decode RFC1 single-qword command selection, FREEZE and drain witnesses."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

ID = 2491
MI_DP = 0x20
DPC_BUSY = 0x740
BAD_DRAIN = 8
IRQ_WAIT = 512
HEADER = struct.Struct(">4s12I")
ROW = struct.Struct(">69I")
ROUTES = (
    "nop-freeze", "fullsync-freeze", "add-freeze", "remove-freeze",
    "add-before-16", "add-before-64", "add-after-16", "add-after-64",
    "add-live", "remove-live", "nop-live", "fullsync-live",
)
DEVICES = ("ri", "beam", "vi", "hstart", "sp", "mi", "ai_len", "ai_status", "pi", "si")
SNAPSHOT = ("open", "current", "current_close", "status", "status_close", "mi", "mi_close")


def delta(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def snapshot(words, origin):
    snap = dict(zip(SNAPSHOT, words, strict=True))
    snap["current_age"] = [delta(snap[k], origin) for k in ("open", "current_close")]
    snap["status_age"] = [delta(snap[k], origin) for k in ("current_close", "status_close")]
    snap["mi_age"] = [delta(snap[k], origin) for k in ("status_close", "mi_close")]
    return snap


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "RFC1"):
            raise ValueError("Expected a published RFC1 mailbox")
    (magic, version, full, count, expected, stride, flags, command, code,
     start_pc, edit_pc, freeze_pc, current_pc) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"RFC1", 1, ROW.size) or full not in (0, 1)
            or count > expected or len(raw) != HEADER.size + count * stride
            or (mailbox is not None and full != mailbox["parameter"])):
        raise ValueError("Invalid RFC1 capture layout")
    per_pass = (6 if full else 2) * 2 * len(ROUTES)
    if expected != per_pass * (2 if full else 1):
        raise ValueError("Unexpected number of planned RFC1 visits")
    if (edit_pc - start_pc, freeze_pc - start_pc, current_pc - start_pc) != (8, 12, 20):
        raise ValueError("RFC1 adjacent launch and read positions changed")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, phase, bank, route, errors = w[:5]
        cell = i if not visit else expected - i - 1
        if (visit, phase, bank, route) != (i // per_pass, cell // (2 * len(ROUTES)) * (1 if full else 3),
                                         (cell & 1) ^ ((cell // 2) & 1), cell // 2 % len(ROUTES)):
            raise ValueError(f"Unexpected RFC1 visit {i}")
        anchor_lo, anchor_hi, old_ri, new_ri = w[25:29]
        stamps = w[29:33]
        origin = stamps[-1]
        early, held = snapshot(w[33:40], origin), snapshot(w[40:47], origin)
        thaw = w[47:49]
        irq_last_neg, irq_open, irq_close, irq_mi = w[49:53]
        terminal = dict(zip(("open","current","status","start","end","close"), w[62:68], strict=True))
        after = dict(zip(DEVICES,w[15:25],strict=True))
        drained = terminal["current"] == command + 8 and not (terminal["status"] & DPC_BUSY or errors & BAD_DRAIN)
        irq_horizon = delta(irq_close, thaw[1])
        if not drained:
            selected = "undrained"
        elif after["mi"] & MI_DP:
            selected = "FullSync"
        elif irq_horizon >= IRQ_WAIT:
            selected = "NOP"
        else:
            selected = "incomplete IRQ observation"
        rows.append(dict(visit=visit, phase=phase, bank=bank, route=ROUTES[route], flags=errors,
                         before=dict(zip(DEVICES,w[5:15],strict=True)), after=after,
                         anchor=[anchor_lo,anchor_hi,old_ri,new_ri],
                         origin_after_bank=[delta(origin,anchor_hi),delta(origin,anchor_lo)],
                         stamp=stamps, early=early, held=held, thaw=thaw,
                         irq_raw=[irq_last_neg,irq_open,irq_close,irq_mi],
                         first_poll_positive=[delta(irq_open,thaw[0]),delta(irq_close,thaw[0])] if irq_mi & MI_DP else None,
                         drained=drained, irq_horizon=irq_horizon, selected=selected,
                         done=w[53], initial_words=w[54:58], final_words=w[58:62],
                         terminal=terminal, ack=w[68]))
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), full=full, count=count, expected=expected,
                flags=flags, command=command, code=code, start_pc=start_pc, edit_pc=edit_pc, freeze_pc=freeze_pc,
                current_pc=current_pc, rows=rows)


def summarize(result):
    print(f"{result['count']}/{result['expected']} RFC1 visits, guest flags {result['flags']:#x}")
    print(f"command {result['command']:#x}, START SW {result['start_pc']:#x}, CURRENT LW {result['current_pc']:#x}")
    for route in ROUTES:
        rows = [r for r in result["rows"] if r["route"] == route]
        if not rows:
            continue
        cursors = sorted({(r["early"]["current"] - result["command"], r["held"]["current"] - result["command"]) for r in rows})
        choices = sorted({r["selected"] for r in rows})
        irq = [value for r in rows if r["first_poll_positive"] for value in r["first_poll_positive"]]
        print(route, len(rows), "early/held", cursors, "selection", choices,
              "IRQ Count after thaw", (min(irq), max(irq)) if irq else None,
              "flags", sorted({r["flags"] for r in rows}))
    for r in result["rows"]:
        if r["flags"]:
            print("First flagged visit", r)
            break


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        result = decode(args.raw.read_bytes())
    except (ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    summarize(result)
    return int(bool(result["flags"] or result["count"] != result["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
