#!/usr/bin/env python3
"""Decode RIE1 read-only and explicit RI error-latch packets."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEAD = """magic version id snapshots count expected stride failed
    entry_stamp entry_begin entry_end entry_metadata entry_refresh
    mi_version reset_type tv_type memory code read_pc load_pc clear_pc
    vi_control vi_h_start vi_v_start initial_mode restored_mode restored_config
    restored_select restored_refresh restored_vi_control restored_vi_h_start
    restored_vi_v_start canary_left canary_center canary_right cleanup_armed active_ready""".split()
SNAP = "predecessor reverse vi_before vi_after lo hi first_prev last_prev".split()
REGS = "mode config current_load select refresh latency error bank_status".split()
ARM = "visit target address mode_requested clear_word beam_before beam_after refresh_before refresh_after failed".split()
TRIAL = """error_before current_before load_lo value load_hi error_after current_after error_repeat
    current_repeat mode_original mode_applied error_mode current_mode clear_lo clear_hi error_clear
    current_clear mode_restored""".split()
PORTS = (0xa4300004, 0xa4600014, 0xa4600014, 0xa4300004)
TARGETS = ("mmio", "installed", "absent")
NO_CLEAR = 0xffffffff


def words(raw, offset, names):
    parser = Struct(f">{len(names)}I")
    if offset + parser.size > len(raw):
        raise ValueError("truncated RIE1 packet")
    return dict(zip(names, parser.unpack_from(raw, offset), strict=True)), offset + parser.size


def count_difference(a, b):
    return (a - b) & 0xffffffff


def decode(raw):
    header = None
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
    p, offset = words(raw, 0, HEAD)
    if (p["magic"] != int.from_bytes(b"RIE1", "big") or p["version"] != 1 or
            p["id"] not in (2407, 2408) or p["snapshots"] > 4 or p["stride"] != 112 or
            p["expected"] != (0 if p["id"] == 2407 else 56) or p["count"] > p["expected"]):
        raise ValueError("invalid RIE1 packet header")
    p["magic"] = "RIE1"
    p["snapshot_data"], p["rows"] = [], []
    for i in range(4):
        s, offset = words(raw, offset, SNAP)
        registers, offset = words(raw, offset, REGS)
        if i < p["snapshots"]:
            order = tuple(reversed(REGS)) if s["reverse"] else tuple(REGS)
            s["registers"] = dict(zip(order, registers.values(), strict=True))
            s["read_order"] = order
            s["count_span"] = count_difference(s["hi"], s["lo"])
            s["since_elf_entry"] = [count_difference(s[k], p["entry_begin"]) for k in ("lo", "hi")]
            p["snapshot_data"].append(s)
    for _ in range(p["count"]):
        r, offset = words(raw, offset, ARM)
        r["sample"], offset = words(raw, offset, TRIAL)
        if r["target"] >= len(TARGETS):
            raise ValueError("invalid RIE1 stimulus")
        r["stimulus"] = TARGETS[r["target"]]
        r["clear_written"] = r["clear_word"] != NO_CLEAR
        s = r["sample"]
        r["load_span"] = count_difference(s["load_hi"], s["load_lo"])
        r["clear_span"] = count_difference(s["clear_hi"], s["clear_lo"]) if r["clear_written"] else None
        p["rows"].append(r)
    if offset != len(raw):
        raise ValueError("incorrect RIE1 packet length")
    if header:
        if header["status"] or header["parameter"] or header["id"] != p["id"] or header["raw_magic"] != "RIE1":
            raise ValueError("invalid RIE1 mailbox")
        p["result"] = header["result"]
    p["active_state"] = (
        "not_requested" if p["id"] == 2407 else
        "skipped" if header and header["result"][0] == 5 else
        "incomplete" if p["count"] != p["expected"] else "captured"
    )
    return p


def check(p):
    kind, observed, lower, upper = p.get("result", (1, 0, 0, 0))
    if p["failed"] or kind not in (1, 8) or (kind == 8 and not lower <= observed <= upper):
        failed = [(i, r["failed"]) for i, r in enumerate(p["rows"]) if r["failed"]]
        raise ValueError(f"RIE1 reported flags {p['failed']:#x}, failed rows {failed}, result {p.get('result')}")
    if ([s["predecessor"] for s in p["snapshot_data"]] != list(PORTS) or
            [s["reverse"] for s in p["snapshot_data"]] != [0, 1, 0, 1]):
        raise ValueError("incorrect RIE1 snapshot schedule")
    if p["id"] == 2407:
        return
    if not p["active_ready"] or p["count"] != p["expected"]:
        raise ValueError("RIE1 active scope was skipped or incomplete")
    keys = ("target", "mode_requested", "clear_word")
    for start, width in ((0, 4), (8, 24)):
        a, b = p["rows"][start:start + width], p["rows"][start + width:start + width * 2]
        if any(tuple(r[k] for k in keys) != tuple(s[k] for k in keys)
               for r, s in zip(a, reversed(b), strict=True)):
            raise ValueError("RIE1 matrix is not reciprocal")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        result = decode(path.read_bytes())
        if args.check:
            check(result)
        output[str(path)] = result
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
