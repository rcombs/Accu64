#!/usr/bin/env python3
"""Decode SMP1 and compare matched RSP incoming rows across local banks."""

from argparse import ArgumentParser
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_rdp_sustained_rsp import CLOCK_FIELDS
from check_rdp_triangle_pipeline import delta
from check_sp_tiny_read import HEADER_FIELDS, ROW_FIELDS, SP_STATE, describe_row, paired, phase
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s40I")
ROW = Struct(">144I")
SMP_HEADER = HEADER_FIELDS + ["local_bytes", "proof_local"]
SMP_ROW = ROW_FIELDS[:6] + ["imem"] + ROW_FIELDS[6:]
SMP_ROW[SMP_ROW.index("local_hash"):SMP_ROW.index("cpu_backing")] = ["dmem_hash", "imem_hash", "worker_hash"]
KEYS = ("treatment", "width", "imem", "clean", "dma")


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (1543, 0, 0):
            raise ValueError("expected a #1543 SMP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated SMP1 header")
    p = dict(zip(SMP_HEADER, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["repetitions"]) != (b"SMP1", 1, ROW.size, 64):
        raise ValueError("unsupported SMP1 format")
    if (p["count"] != 2 * p["per_visit"] or p["completed"] > p["count"]
            or len(raw) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("invalid SMP1 reciprocal count or size")
    p["magic"] = "SMP1"
    p["rows"] = rows = []
    words = len(SMP_ROW)
    clock_end = words + len(CLOCK_FIELDS)
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        r = dict(zip(SMP_ROW, values[:words], strict=True))
        r["clock"] = dict(zip(CLOCK_FIELDS, values[words:clock_end], strict=True))
        r["polls"] = values[clock_end:]
        describe_row(p, r)
        rows.append(r)
    return p


def check(p):
    rows, half = p["rows"], p["per_visit"]
    if p["errors"] or len(rows) != p["count"]:
        raise ValueError(f"SMP1 incomplete or failed, {len(rows)}/{p['count']} and flags {p['errors']:#x}")
    for a, b in zip(rows[:half], reversed(rows[half:]), strict=True):
        if a["visit"] != 0 or b["visit"] != 1 or any(a[k] != b[k] for k in KEYS):
            raise ValueError("SMP1 reciprocal order mismatch")
    for r in rows:
        expected = 0x21 if r["treatment"].startswith("draw") else 1
        if r["flags"] or r["groups"] != p["repetitions"] or r["pending"] & 0x21 != expected or r["ack"] & 0x21:
            raise ValueError("SMP1 per-visit witness failure")
        if r["dma"]:
            local = (r["imem"] << 12) + p["local"] + r["width"]
            source = (p["source"] ^ p["toggle"]) + r["width"]
            good = (r["sp_mem"], r["sp_dram"], r["sp_rd"]) == (local, source, 0xFF8) and all(r["polls"])
        else:
            good = all(r["polls"][i] == 1 for i in range(p["repetitions"]))
            good &= all(r[f"sp_{k}"] == r[f"pre_{k}"] for k in SP_STATE[2:])
        if not good:
            raise ValueError("SMP1 cursor or BUSY witness failure")


def joint(i, d, i_control, d_control):
    result = {
        "phase": phase(i, d, i_control, d_control),
        "sp_count": delta(delta(i["sp_complete"], i_control["sp_complete"]),
                          delta(d["sp_complete"], d_control["sp_complete"])),
    }
    for key, value in (("cpu_loads", lambda r: r["cpu_loads"]), ("poll_total", lambda r: sum(r["polls"]))):
        result[key] = value(i) - value(d) - value(i_control) + value(d_control)
    if all("dp_complete" in r for r in (i, d, i_control, d_control)):
        result["dp_count"] = delta(delta(i["dp_complete"], i_control["dp_complete"]),
                                  delta(d["dp_complete"], d_control["dp_complete"]))
    return result


def summarize(p):
    rows = {(r["visit"], *(r[k] for k in KEYS)): r for r in p["rows"] if not r["flags"] and "sp_complete" in r}
    contrasts = {}
    for (visit, treatment, width, imem, clean, dma), r in rows.items():
        k = f"{visit}/{treatment}/{width}/{imem}/{clean}/{dma}"
        out = {}
        same = (visit, treatment, width)
        dry = rows.get((*same, imem, clean, 0))
        dmem = rows.get((*same, 0, clean, dma))
        warm = rows.get((*same, imem, 0, dma))
        if dma and dry:
            out["read_minus_dry"] = paired(r, dry)
        if clean and warm:
            out["clean_minus_warm"] = paired(r, warm)
        if imem and dmem:
            out["imem_minus_dmem"] = paired(r, dmem)
            d_dry = rows.get((*same, 0, clean, 0))
            d_warm = rows.get((*same, 0, 0, dma))
            if dma and dry and d_dry:
                out["destination_minus_dry_interaction"] = joint(r, dmem, dry, d_dry)
            if clean and warm and d_warm:
                out["destination_minus_warm_interaction"] = joint(r, dmem, warm, d_warm)
        if width != 320 and not imem:
            anchor = rows.get((visit, treatment, 320, 0, clean, dma))
            if anchor:
                out["dmem_minus_320"] = paired(r, anchor)
        if treatment.startswith("draw"):
            parked = rows.get((visit, "open-park", width, imem, clean, dma))
            if parked:
                out["draw_minus_open_park"] = paired(r, parked)
        if out:
            contrasts[k] = out
    return contrasts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true", help="include raw clocks, witnesses, and BUSY ordinals")
    parser.add_argument("--check", action="store_true", help="verify the complete reciprocal packet")
    args = parser.parse_args()
    p = decode(args.raw.read_bytes())
    if args.check:
        check(p)
    p["contrasts"] = summarize(p)
    p["row_flags"] = Counter(r["flags"] for r in p["rows"])
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
