#!/usr/bin/env python3
"""Decode RRC1 service witnesses and their release-relative Count brackets."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER_FIELDS = (
    "magic version profile count flags stride origin h v control entry_pc open_pc offer_pc access_pc tap_pc elapsed"
).split()
KEY = "client role place swap phase parcel age".split()
ROW_FIELDS = KEY + (
    "framebuffer depth texture cpu donor target end open_first open_half open_last offer_lo offer_hi "
    "access_lo access_hi result prime tap_lo tap_hi tap_value gate_lo gate_hi gate_current gate_status "
    "ri_before ri_after beam dpc_before sp_before tmem_before pipe_before current status mi_before_sync "
    "tmem_after pipe_after sp_status sp_cursor sample0 sample1 sync_mi ack final_color final_depth texel flags "
    "mismatch control_lo control_hi"
).split()
HEADER = struct.Struct(">16I")
ROW = struct.Struct(">55I")
CLIENTS = ("nop", "texture-mask", "loadblock", "color-write", "color-read", "z-disabled", "z-read", "z-write")
ROLES = ("quiet", "cpu", "sp", "current", "status", "counter", "sp-local", "tag-before", "tag-live", "tag-after",
         "cpu-target", "sp-target", "cpu-started", "sp-started", "cpu-before", "sp-before", "cpu-after", "sp-after")
BLUE, RED, FAR_Z, DRAW_Z, PLAIN = 0x003F, 0xF801, 0xFFFC, 0x0200, 0x06C0
BLEND_BLUE, BLEND_RED, CONSUME, GUARD, CLOCK_MASK = 0x035E, 0x7B40, 0x5A5A, 0x69784219, 0xFFFFFF
WRITERS = {3, 7}
EXPECTED = {1: 1176, 2: 1176, 3: 52}


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def read_capture(path):
    data = unwrap(path.read_bytes())
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    head = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (head["magic"], head["version"], head["stride"]) != (0x52524331, 1, ROW.size):
        raise ValueError("Invalid RRC1 header")
    rows = [dict(zip(ROW_FIELDS, r, strict=True)) for r in ROW.iter_unpack(data[HEADER.size:])]
    if len(rows) != head["count"] or (not head["flags"] and EXPECTED.get(head["profile"]) != len(rows)):
        raise ValueError("Incomplete RRC1 packet")
    if mailbox:
        expected = [2 if head["flags"] else 1, head["flags"], 0, 0]
        if (mailbox["id"], mailbox["parameter"], mailbox["result"]) != (4026, head["profile"], expected):
            raise ValueError("RRC1 mailbox verdict differs from its packet")
    return head, rows


def window(row, event):
    return [delta(row[event + "_" + side], row["offer_hi"]) for side in ("lo", "hi")]


def tag_pair(word, before, after, mask=0xFFFF, store=None):
    def state(p):
        if p == store:
            return "cpu-store"
        return "old" if p == before else "new" if p == after else "other"

    return [state((word >> shift) & mask) for shift in (16, 0)]


def analyse(rows):
    rows_out = []
    for r in rows:
        role, client = r["role"], r["client"]
        label = ROLES[role]
        result = r["result"] ^ CONSUME
        out = {
            "schedule": {k: r[k] for k in KEY}, "client": CLIENTS[client], "role": label,
            "addresses": {k: r[k] for k in ("framebuffer", "depth", "texture", "cpu", "donor", "target", "end")},
            "offer_count": window(r, "offer"), "access_count": window(r, "access"), "access_result": result,
            "register_or_local_tap": {"count": window(r, "tap"), "value": r["tap_value"]}
                if label in ("current", "status", "counter", "sp-local") else None,
            "after_intake": {"count": window(r, "gate"), "current": r["gate_current"], "status": r["gate_status"],
                             "full_triangle_received": r["gate_current"] == r["end"]}
                if label.endswith("-started") else None,
            "ordered_control_count": window(r, "control") if label.endswith(("-before", "-after")) else None,
            "environment": {k: r[k] for k in ("ri_before", "ri_after", "beam", "dpc_before", "sp_before")},
            "completion": {k: r[k] for k in ("current", "status", "mi_before_sync", "sync_mi", "ack",
                                             "sp_status", "sp_cursor", "sample0", "sample1")},
            "counter_deltas": {
                "tmem": (r["tmem_after"] - r["tmem_before"]) & CLOCK_MASK,
                "pipe": (r["pipe_after"] - r["pipe_before"]) & CLOCK_MASK,
            },
            "final_color": r["final_color"], "final_depth": r["final_depth"], "texture_source": r["texel"],
            "data_witness": None, "flags": r["flags"],
        }
        if label.startswith("tag-"):
            # A raw red store on a framebuffer word is distinguishable
            # from the red-input blender result and can survive the draw.
            levels = {2: (BLUE, RED, 0xFFFF), 4: (BLEND_BLUE, BLEND_RED, 0xFFFE, RED & ~1),
                      6: (PLAIN, BLUE & ~1, 0xFFFE)}[client]
            out["data_witness"] = {"read_input": tag_pair(r["final_color"], *levels)}
        if client in WRITERS and label in (
            "cpu-target", "sp-target", "cpu-started", "sp-started", "sp-local",
            "cpu-before", "sp-before", "cpu-after", "sp-after",
        ):
            levels = (BLUE & ~1, PLAIN, 0xFFFE) if client == 3 else (FAR_Z, DRAW_Z, 0xFFFF)
            words = [result] if label in ("cpu-target", "cpu-started") else (
                [r["sample0"]] if label.startswith("cpu-") else [r["sample0"], r["sample1"]]
            )
            out["data_witness"] = {"writer_visible_in_read": [tag_pair(word, *levels) for word in words]}
            if label == "sp-local":
                out["data_witness"]["at_local_tap"] = "unpublished" if r["tap_value"] == GUARD else (
                    tag_pair(r["tap_value"], *levels)
                )
        rows_out.append(out)
    return rows_out


def effects(rows):
    cohorts = defaultdict(dict)
    for r in rows:
        k = r["schedule"]
        if r["role"] in ("quiet", "cpu", "sp", "current", "status", "counter"):
            cohorts[tuple(k[field] for field in KEY if field != "role")][r["role"]] = r
    contrasts = []
    for key, roles in cohorts.items():
        if not {"quiet", "cpu", "sp"} <= roles.keys():
            continue
        quiet, cpu, sp = (roles[k] for k in ("quiet", "cpu", "sp"))
        contrasts.append({
            "schedule": key,
            "offer_widths": {k: r["offer_count"][1] - r["offer_count"][0] for k, r in roles.items()},
            "cpu_elapsed_minus_dry_count": ((cpu["access_count"][1] - cpu["access_count"][0]) -
                                            (quiet["access_count"][1] - quiet["access_count"][0])),
            "counter_contrasts": {event: {
                k: r["counter_deltas"][event] - quiet["counter_deltas"][event]
                for k, r in (("cpu", cpu), ("sp", sp))
            } for event in ("tmem", "pipe")},
        })
    return contrasts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    args = parser.parse_args()
    head, raw = read_capture(args.packet)
    if args.reciprocal:
        other, counterpart = read_capture(args.reciprocal)

        def schedule(rows):
            return Counter(tuple(r[k] for k in KEY) for r in rows)

        if {head["profile"], other["profile"]} != {1, 2} or schedule(raw) != schedule(counterpart):
            raise ValueError("RRC1 reciprocal schedules differ")
    rows = analyse(raw)
    print(json.dumps({"header": head, "rows": rows, "matched_effects": effects(rows)}, indent=2))


if __name__ == "__main__":
    main()
