#!/usr/bin/env python3
"""Decode AKR1 phase-resolved PI local returns and posted acknowledgment."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


TEST = 2858
PHASES = 6
RETURN = ("dependent", "independent", "one-slot", "dry")
SHAPES = ((5, False, True), (5, True, True), (0, False, False)) + tuple(
    (gap, sync, False) for gap in (1, 2, 3, 4, 5, 6, 12, 64) for sync in (False, True)
) + ((0, False, False),)
ISSUE = len(SHAPES) - 1
COMPACT = (0, 1, 2, 17, ISSUE)
HEADER = Struct(">4s17I")
ROW = Struct(">36I")
HEAD_FIELDS = """magic version stride parameter count expected flags origin entry body sink source
                 dest elapsed vi_control h_start v_start ri_restored""".split()
ROW_FIELDS = """arm pending phase flags cycles pi_before pi_after mi_before mi_after cleared_mi
                dram_after cart_after ri_before ri_after edge_lo edge_hi completion_lo completion_hi
                sink0 sink1 sink2 sink3 origin requested_phase input
                open0 open1 open close close1 close2 ack_hi clear_lo value tag_before tag_after""".split()


def delta(end, start):
    return (end - start) & 0xffffffff


def treatment(arm):
    if arm < len(RETURN):
        return {"sequence": "return", "kind": RETURN[arm], "read_slot": 3,
                "store_slot": 5 if arm == 2 else 4}
    shape, ack = divmod(arm - len(RETURN), 2)
    gap, sync, anchor = SHAPES[shape]
    return {"sequence": "ack", "shape": shape, "ack": bool(ack), "gap": gap,
            "sync": sync, "anchor": anchor, "issue_only": shape == ISSUE,
            "read_slot": None if shape == ISSUE else gap + 1}


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "AKR1"):
            raise ValueError("expected an AKR1 mailbox")
    if len(blob) < HEADER.size:
        raise ValueError("truncated AKR1 header")
    p = dict(zip(HEAD_FIELDS, HEADER.unpack_from(blob), strict=True))
    parameter = p["parameter"]
    arms = list(range(len(RETURN)))
    for shape in range(len(SHAPES)) if parameter else COMPACT:
        arms.extend((len(RETURN) + 2 * shape, len(RETURN) + 2 * shape + 1))
    if (p["magic"] != b"AKR1" or p["version"] != 2 or p["stride"] != ROW.size
            or parameter not in (0, 1, 2) or p["count"] > p["expected"]
            or p["expected"] != len(arms) * 2 * PHASES
            or len(blob) != HEADER.size + p["count"] * ROW.size
            or (mailbox is not None and parameter != mailbox["parameter"])):
        raise ValueError("invalid AKR1 geometry")
    p["magic"] = "AKR1"
    p["mailbox"] = mailbox
    p["rows"] = []
    for i, raw in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        group, slot = divmod(i, 2 * PHASES)
        if parameter == 2:
            group, slot = len(arms) - 1 - group, 2 * PHASES - 1 - slot
        if raw[:3] != (arms[group], (slot ^ group) & 1, slot // 2):
            raise ValueError(f"invalid AKR1 visit order at row {i}")
        row.update(treatment(row["arm"]))
        row["open_half"] = delta(row["open1"], row["open0"]) - 1
        row["close_half"] = delta(row["close1"], row["close"]) - 1
        row["read_pc"] = p["body"] + 4 * row["read_slot"] if row["read_slot"] is not None else None
        if row.get("anchor") and not row["flags"]:
            # Both outer halves are exact. ACK_HI and CLEAR_LO are
            # deliberately the original single Count reads inside PDP1.
            end = 2 * delta(row["close"], row["ack_hi"]) + row["close_half"]
            row["ack_close_to_mi_close_cpu_clocks"] = [end - 1, end]
            row["ack_close_to_mi_close_count"] = delta(row["close"], row["ack_hi"])
        p["rows"].append(row)
    issue = {(r["phase"], r["pending"], r["ack"]): r["cycles"]
             for r in p["rows"] if r.get("issue_only") and not r["flags"]}
    for row in p["rows"]:
        if not row.get("anchor") or row["flags"]:
            continue
        clocks = issue.get((row["phase"], row["pending"], row["ack"]))
        if clocks is not None and (row["open_half"] + clocks) // 2 == delta(row["ack_hi"], row["open"]):
            row["calibrated_ack_close_to_mi_close_cpu_clocks"] = row["cycles"] - clocks
    return p


def contrasts(p):
    cells = {(r["arm"], r["phase"], r["pending"]): r for r in p["rows"] if not r["flags"]}
    results = []
    for r in cells.values():
        arm, phase, pending = r["arm"], r["phase"], r["pending"]
        if r["sequence"] == "return":
            control = cells.get((len(RETURN) - 1, phase, pending))
            name = "return_minus_no_load"
        elif r["ack"]:
            control = cells.get((arm - 1, phase, pending))
            name = "ack_minus_no_write"
        else:
            continue
        if control is not None:
            results.append(dict(arm=arm, phase=phase, pending=pending, control=control["arm"],
                                cpu_clocks=r["cycles"] - control["cycles"], comparison=name))
        if r["sequence"] == "return" and arm in (0, 2):
            control = cells.get((1, phase, pending))
            if control is not None:
                results.append(dict(arm=arm, phase=phase, pending=pending, control=1,
                                    cpu_clocks=r["cycles"] - control["cycles"], comparison="store_minus_independent"))
    return results


def summarize(p):
    print(f"{p['count']}/{p['expected']} visits, flags {p['flags']:#x}, elapsed {p['elapsed'] / 46875:.3f} ms")
    print("Arm | shape | pending | CPU clocks at physical opening phases 0 through 5")
    matrix = {(r["arm"], r["pending"], r["phase"]): r for r in p["rows"]}
    for arm, pending in sorted({key[:2] for key in matrix}):
        kind = treatment(arm)
        label = kind.get("kind")
        if label is None:
            if kind["issue_only"]:
                label = "issue only"
            else:
                label = f"{'anchor' if kind['anchor'] else kind['gap']} {'sync' if kind['sync'] else 'nop'}"
            label += " write" if kind["ack"] else " no-write"
        samples = [matrix.get((arm, pending, phase)) for phase in range(PHASES)]
        values = " ".join(f"{r['cycles']:3}" if r and not r["flags"] else "  -" for r in samples)
        print(f"{arm:3} | {label:20} | {pending} | {values}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    summarize(packet)
    if args.json:
        packet["contrasts"] = contrasts(packet)
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check and (packet["flags"] or packet["count"] != packet["expected"]
                       or any(r["flags"] for r in packet["rows"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
