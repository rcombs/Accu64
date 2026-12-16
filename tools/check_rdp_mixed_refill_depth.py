#!/usr/bin/env python3
"""Decode the MCR2 mixed-refill depth and color-placement crossover."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_mixed_refills import (
    FIELDS, ITERATIONS, MODES, ROW as WORK_ROW, ROW_FIELDS, compare, contrast, decode_work,
)
from scope_mailbox import decode as decode_mailbox

MAGIC = 0x4D435232
ID = 1537
FIELDS = (*FIELDS, "color_other", "no_z", "draws")
HEADER = Struct(f">{len(FIELDS)}I")
ROW = Struct(f">{WORK_ROW.size // 4 + 2}I")
ARMS = 2 * 2 * 2 * 2 * len(MODES)
AXES = ("placement", "z")
DPC_IDLE_MASK = 0x772
SIGNS = (1, -1, -1, 1, -1, 1, 1, -1)


def treatment_contrasts(rows, effects):
    raster = {(r["visit"], r["scanout"], r["work"], r["placement"], r["z"]): r
              for r in effects if r["kind"] == "mixed_interaction_raster"}
    for (visit, scanout, work, placement, z), reference in raster.items():
        label = dict(visit=visit, scanout=scanout, work=work)
        reference_terms = [(rows[i - 1], -sign) for i, sign in zip(reference["rows"], SIGNS, strict=True)]
        if not z and (candidate := raster.get((visit, scanout, work, placement, 1))):
            terms = [(rows[i - 1], sign) for i, sign in zip(candidate["rows"], SIGNS, strict=True)]
            yield contrast(terms + reference_terms, kind="z_on_minus_off", placement=placement, **label)
        if not placement and (candidate := raster.get((visit, scanout, work, 1, z))):
            terms = [(rows[i - 1], sign) for i, sign in zip(candidate["rows"], SIGNS, strict=True)]
            yield contrast(terms + reference_terms, kind="relocated_minus_original", z=z, **label)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, 0, "MCR2"):
            raise ValueError("expected a #1537 MCR2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short MCR2 header")
    packet = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (packet["magic"], packet["version"], packet["count"], packet["stride"], packet["iterations"]) != (
            MAGIC, 1, 2 * ARMS, ROW.size, ITERATIONS):
        raise ValueError("unsupported MCR2 packet layout")
    if packet["completed"] > packet["count"] or len(raw) != HEADER.size + packet["completed"] * ROW.size:
        raise ValueError("MCR2 length disagrees with its completed count")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(i, ARMS)
        if visit:
            arm = ARMS - 1 - arm
        setting, mode = divmod(arm, len(MODES))
        placement, z, visible, draw = setting >> 3, setting >> 2 & 1, setting >> 1 & 1, setting & 1
        row = dict(zip(ROW_FIELDS, words[:len(ROW_FIELDS)], strict=True))
        row["placement"], row["z"] = words[-2:]
        if (row["visit"], row["mode"], row["draw"], row["spacing"], row["visible"], *words[-2:]) != (
                visit, mode, draw, 0, visible, placement, z):
            raise ValueError(f"unexpected MCR2 schedule at row {i + 1}")
        row.update(color=packet["color_other"] if placement else packet["color"],
                   depth=packet["depth"], render_mode=packet["mode"] if z else packet["no_z"])
        rows.append(decode_work(row, words[:-2], i + 1))

    effects = list(compare(rows, AXES))
    packet.update(rows=rows, sha256=sha256(raw).hexdigest(), contrasts=effects,
                  treatment_contrasts=list(treatment_contrasts(rows, effects)))
    return packet


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        bad = [(r["sequence"], r["work"], f"{r['errors']:#x}") for r in packet["rows"] if r["errors"]]
        raise ValueError(f"MCR2 guest result {packet['completed']}/{packet['count']}, "
                         f"flags {packet['errors']:#x}, rows {bad[:16]}")
    fields = ("phase", "launch", "age", "list", "color", "color_other", "depth", "texture", "scan", "cpu_i", "cpu_d",
              "i_alias", "d_alias", "sampler", "live", "load_pc", "call_pc", "short_gap", "draws", "mode", "no_z")
    expected = (192, 576, 49152, 0x500000, 0x508000, 0x1a8000, 0x3c8000, 0x555000, 0x560000,
                0x420000, 0x422800, 0x4000, 0x2000, 0x801ea000, 0x801ec000, 0x801ea264, 0x801ea2a8,
                4, 16, 0x005041fc, 0x005041cc)
    if tuple(packet[k] for k in fields) != expected:
        raise ValueError("MCR2 placement, launch, sampler or render mode differs")

    colors, depths, lists, backing = {}, {}, {}, {}
    for row in packet["rows"]:
        s = row["sample"]
        draw, z = row["draw"], row["z"]
        pixels = 96 * 224 if draw else 0
        before, after = s["before"], s["after"]
        busy = before["status"] & DPC_IDLE_MASK and after["status"] & DPC_IDLE_MASK
        if (s["steps"] != ITERATIONS or row["bytes"] != 2696 or not 0 < row["count"] < 8192 or
                row["pixels"] != pixels or row["depth_pixels"] != (pixels if z else 0) or row["guards"] or
                row["data_hash"] != backing.setdefault(s["dirty"], row["data_hash"]) or
                row["command_hash"] != lists.setdefault(draw, row["command_hash"]) or
                row["color_hash"] != colors.setdefault(draw, row["color_hash"]) or
                row["depth_hash"] != depths.setdefault((draw, z), row["depth_hash"]) or
                (before["mi"] | after["mi"] | row["ack"]) & 0x20 or
                bool(row["pending"] & 0x20) != bool(draw) or
                (row["dpc_start"], row["dpc_end"], row["dpc_current"]) != (packet["list"], s["end"], s["end"]) or
                (draw and not (s["start"] < before["current"] <= after["current"] < s["end"] and busy)) or
                (not draw and (before["current"] != s["end"] or after["current"] != s["end"] or
                               (before["status"] | after["status"]) & DPC_IDLE_MASK))):
            raise ValueError(f"MCR2 witness mismatch at row {row['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
