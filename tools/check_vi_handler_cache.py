#!/usr/bin/env python3
"""Decode fixed-layout VI entry, save, dispatch and return intervals."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s47I")
ARM = Struct(">180I")
HEAD = """
magic version count completed flags stride arms vector handler dispatch runner spin spin_end resume frame live
i_alias i_sham d_alias d_sham d_sink i_lines d_lines save_lines anchor line
vector_before0 vector_before1 vector_after0 vector_after1 mask_before mask_after status_before status_after
vi_control vi_origin vi_width vi_intr vi_current vi_burst vi_vsync vi_hsync vi_leap vi_hstart vi_vstart
vi_vburst vi_x_scale vi_y_scale
""".split()
ARM_NAMES = "visit mode flags ri_before ri_after stack_errors victim_errors".split()
STAMP = """
pre_beam beam edge_lo edge_hi enable arm_mi entry saved dispatch body_end eret resume epc cause
entry_sr exit_sr mi_before mi_after irq_beam checksum reg_errors done timeout stack
""".split()
MODES = ("warm", "i-only", "d-only", "both", "both-dirty")
INTERVALS = {
    "entry_to_save": ("entry", "saved"),
    "save_to_dispatch": ("saved", "dispatch"),
    "dispatch_to_data": ("dispatch", "body_end"),
    "data_to_eret": ("body_end", "eret"),
    "eret_to_resume": ("eret", "resume"),
    "entry_to_dispatch": ("entry", "dispatch"),
    "entry_to_resume": ("entry", "resume"),
}


def unpack_stamp(words):
    s = dict(zip(STAMP, words, strict=True))
    if s["done"]:
        s["enable_aperture"] = interval(s["enable"], s["enable"], s["edge_lo"], s["edge_hi"])
        s["entry_from_anchor"] = interval(s["entry"], s["entry"], s["edge_lo"], s["edge_hi"])
        s["spans"] = {section: signed(s[close], s[opening]) for section, (opening, close) in INTERVALS.items()}
    return s


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1552, 0, 0):
            raise ValueError("unexpected VI handler mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("VHC1 truncated header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["arms"], p["d_lines"], p["save_lines"]) != (
            b"VHC1", 1, ARM.size, len(MODES), 28, 16):
        raise ValueError("unsupported VHC1 packet")
    if (not 1 <= p["i_lines"] <= 32 or p["count"] != 4 * p["arms"] or p["completed"] > p["count"] or
            len(raw) != HEADER.size + p["completed"] * ARM.size):
        raise ValueError("VHC1 packet dimensions differ")
    p["magic"] = "VHC1"
    rows = p["rows"] = []
    for i, words in enumerate(ARM.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ARM_NAMES, words[:7], strict=True))
        visit, slot = divmod(i, p["arms"])
        if (r["visit"], r["mode"]) != (visit, len(MODES) - 1 - slot if visit & 1 else slot):
            raise ValueError("VHC1 reciprocal arm mismatch")
        r["repeat"] = unpack_stamp(words[7:31])
        r["first"] = unpack_stamp(words[31:55])
        r["i_before"] = words[55:55 + p["i_lines"]]
        r["i_after"] = words[87:87 + p["i_lines"]]
        r["d_before"] = words[119:147]
        r["d_after"] = words[147:175]
        r["victim_before"] = words[175:177]
        r["victim_after"] = words[177:179]
        r["store"] = words[179]
        r["profile"] = MODES[r["mode"]]
        rows.append(r)
    return p


def check(p):
    if p["flags"] or p["completed"] != p["count"]:
        raise ValueError(f"VHC1 incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    for register in ("vector", "mask", "status"):
        fields = ("0", "1") if register == "vector" else ("",)
        if any(p[f"{register}_before{f}"] != p[f"{register}_after{f}"] for f in fields):
            raise ValueError(f"VHC1 changed {register} across the run")
    for r in p["rows"]:
        if r["flags"] or r["stack_errors"] or r["victim_errors"]:
            raise ValueError("VHC1 per-visit witness failure")
        for kind in ("first", "repeat"):
            s = r[kind]
            if (not s["done"] or s["timeout"] or s["stack"] != p["frame"] or
                    not p["spin"] <= s["epc"] < p["spin_end"] or s["cause"] & 0x47c != 0x400 or
                    not s["mi_before"] & 8 or s["mi_after"] & 8 or s["reg_errors"]):
                raise ValueError("VHC1 wrong interrupt or return witness")


def analyze(p):
    by_visit = {}
    for r in p["rows"]:
        if not r["flags"] and all(s["done"] for s in (r["first"], r["repeat"])):
            by_visit.setdefault(r["visit"], {})[r["profile"]] = r
    cohorts = {}
    for visit, arms in by_visit.items():
        if arms.keys() != set(MODES):
            continue
        openings = {kind: shared(*(r[kind]["enable_aperture"] for r in arms.values()))
                    for kind in ("first", "repeat")}
        entry_span = {kind: {name: r[kind]["entry_from_anchor"] for name, r in arms.items()}
                      for kind in ("first", "repeat")}
        bounds = {kind: {mode: delta(entry_span[kind][mode], entry_span[kind]["warm"])
                         for mode in MODES[1:]} if openings[kind] else {}
                  for kind in ("first", "repeat")}
        sections = {}
        for name in INTERVALS:
            spans = {kind: {mode: arms[mode][kind]["spans"][name] for mode in MODES}
                     for kind in ("first", "repeat")}
            contrasts = {}
            for kind, values in spans.items():
                baseline = values["warm"]
                contrasts[kind] = {
                    **{mode: values[mode] - baseline for mode in MODES[1:]},
                    "both_minus_isolated": values["both"] + baseline - values["i-only"] - values["d-only"],
                    "dirty_minus_clean": values["both-dirty"] - values["both"],
                }
            sections[name] = {
                "spans": spans, "minus_warm": contrasts,
                "first_minus_repeat": {mode: spans["first"][mode] - spans["repeat"][mode] for mode in MODES},
            }
        cohorts[str(visit)] = {"shared_enable": openings, "entry_from_anchor": entry_span,
                               "entry_minus_warm": bounds, "sections": sections}
    return cohorts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check:
        check(p)
    p["contrasts"] = analyze(p)
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
