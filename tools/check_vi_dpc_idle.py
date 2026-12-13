#!/usr/bin/env python3
"""Decode VGD1 held-closed VI visits and compare matched Count intervals."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_vi_h_start_edge import HEADER, decode_fields, delta, intersection, relative, sample

ROW = struct.Struct(">138I")
TREATMENTS = ("drained", "empty", "frozen")
ARMS = len(TREATMENTS) * 2
ADDRESS = 0x1A3C20
DEVICES = ("sp", "status", "start", "end", "current", "clock", "cmd_busy", "pipe_busy",
           "ai_len", "ai_status", "pi", "si", "mi")
TAP = ("lo", "status", "start", "current", "end", "cmd_busy", "mi", "hi")


def decode(raw):
    (_, stride, total, complete, failed, ring, origin, code, write_pc, load_pc,
     *vi) = HEADER.unpack_from(raw)
    if (raw[:4] != b"VGD1" or stride != ROW.size or total != 2 * ARMS
            or complete > total or len(raw) != HEADER.size + total * stride
            or (ring, origin, code, write_pc, load_pc) != (0x1A2000, 0x1A4400, 0x801A2C00, 0x801A2D3C, 0x801A2DF0)):
        raise ValueError("Unexpected VGD1 layout or size")
    if complete and (vi[0], vi[1], vi[2], vi[3], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13]) != (
            0x13016, origin, 320, 1023, 525, 3093, 0x0C150C15, 0, 0x002501FF, 0x1C0, 0x400):
        raise ValueError("Unexpected VGD1 video settings")

    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, phase, tap, mode, flags, initial, last, before_ri, after_ri = w[:9]
        treatment, observer = divmod(i if i < ARMS else total - 1 - i, 2)
        if (visit, phase, tap, mode, *w[98:100]) != (i // ARMS, 2, 0, 2, treatment, observer):
            raise ValueError(f"Unexpected VGD1 visit order at {i}")
        s, prep = w[9:42], w[42:75]
        pre = dict(zip(TAP, w[100:108], strict=True))
        before = dict(zip(DEVICES, w[108:121], strict=True))
        after = dict(zip(DEVICES, w[121:134], strict=True))
        row = dict(visit=visit, treatment=TREATMENTS[treatment], observer=bool(observer), flags=flags,
                   line=384, initial=initial, final_h_start=last, ri=[before_ri, after_ri],
                   pre=pre, before=before, after=after, post_irq=w[134], post_current=w[135],
                   post_status=w[136], post_ack=w[137], **sample(s), preparation=sample(prep))
        rows.append(row)
        if flags:
            continue
        decode_fields(row, w[75:98], 1, 0, False)
        if (s[:6] != (384, 0, 2420, 1632, 3, 0xA01A2000)
                or prep[:6] != (384, 0, 64, 288, 0, 0xA01A2000)
                or any((initial, last, s[31], prep[31]))
                or s[24:27] != (0xA01A2010, 0xA01A2080, 0xA01A2000)
                or not before_ri & 0x20000 or (before_ri ^ after_ri) & ~0x10000):
            raise ValueError(f"Unexpected VGD1 beam or ring guards at {i}")
        snapshots = (before, pre, after) if observer else (before, after)
        if not observer and any(w[101:107]):
            raise ValueError(f"Unexpected VGD1 sham data at {i}")
        for snap in snapshots:
            current, end = snap["current"], snap["end"]
            if snap["mi"] & 0x20:
                raise ValueError(f"Unexpected VGD1 MI.DP at {i}")
            if treatment == 2:
                valid = (snap["status"] & 2 and snap["start"] == ADDRESS and end == ADDRESS + 512
                         and ADDRESS <= current < end and not (current & 7))
            else:
                valid = (snap["status"] & 0x7E3 == (0xA0 if treatment else 0x80)
                         and snap["start"] == ADDRESS - (0 if treatment else 8) and end == current == ADDRESS)
            if not valid or current != before["current"] or (treatment != 2 and snap["cmd_busy"] != before["cmd_busy"]):
                raise ValueError(f"Unexpected VGD1 range or fetch progress at {i}")
        if w[135] != ADDRESS + (512 if treatment == 2 else 0) or bool(w[134] & 0x20) != (treatment == 2) or w[137] & 0x20:
            raise ValueError(f"Unexpected VGD1 thaw or ACK at {i}")

        t = row["witness"]
        edge = row["next_field"]["count"]
        row["opening"] = relative([t["start"]] * 2, edge)
        row["write_phase"] = relative(row["write_issue"], row["launch"]["count"])
        row["dpc_phase"] = relative([pre["lo"], pre["hi"]], edge)
        row["tap_to_load"] = delta(t["start"], pre["hi"])
        row["counts"] = {name: delta(t[name], t["start"]) for name in ("first", "eighth", "end")}
    return dict(sha256=sha256(raw).hexdigest(), total=total, complete=complete, failed=failed,
                video=vi, write_pc=write_pc, load_pc=load_pc, rows=rows)


def compare(report):
    rows = {(r["visit"], r["treatment"], r["observer"]): r for r in report["rows"] if not r["flags"]}
    comparisons = []
    for visit in range(2):
        pairs = [((trial, observer), ("drained", observer)) for trial in TREATMENTS[1:] for observer in (False, True)]
        pairs += [((trial, True), (trial, False)) for trial in TREATMENTS]
        for trial, control in pairs:
            a, b = (rows.get((visit, *key)) for key in (trial, control))
            if a is None or b is None:
                continue
            phase = intersection(a["opening"], b["opening"])
            write = intersection(a["write_phase"], b["write_phase"])
            signed = {key: a["counts"][key] - b["counts"][key] for key in a["counts"]} if phase and write else None
            comparisons.append(dict(visit=visit, trial=trial, control=control, phase=phase, write=write, signed=signed))
    return comparisons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["contrasts"] = compare(report)
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"VGD1 {report['complete']}/{report['total']} visits, flags 0x{report['failed']:03x}")
        for row in report["rows"]:
            state = row["pre"] if row["observer"] else row["before"]
            print(f"visit {row['visit']} {row['treatment']} {'tap' if row['observer'] else 'sham'} "
                  f"DPC {state['status']:#05x} {state['start']:06x}/{state['current']:06x}/{state['end']:06x} "
                  f"{row.get('opening')} {row.get('counts')} flags {row['flags']:#05x}")
        for row in report["contrasts"]:
            print(f"visit {row['visit']} {row['trial']} - {row['control']} at {row['phase']} Count: {row['signed']}")
    if args.check and (report["complete"] != report["total"] or report["failed"]
                       or len(report["contrasts"]) != 14 or any(row["signed"] is None for row in report["contrasts"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
