#!/usr/bin/env python3
"""Decode SWA1 independent third SP_MEM_ADDR and SP_DRAM_ADDR offers."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_write_third_offer import HEAD, HEADER, ROW, WORDS, describe
from scope_mailbox import decode as decode_mailbox

EXTRA = "mem_slot dram_slot mem_rewrite dram_rewrite length_slot irq_slot".split()
ENTRY = Struct(f">{len(ROW + EXTRA) + 3 * WORDS}I")
WIDTHS = (128, 136, 176)


def plans():
    for mem in (*range(9, 16), 54):
        yield 1, mem, 55, 0, 0, 56, 0
    for mem in (*range(10, 16), 54):
        yield 1, mem, 9, 0, 0, 56, 0
    yield 1, 9, 10, 0, 0, 56, 0
    yield 1, 9, 10, 54, 0, 56, 0
    yield 1, 9, 10, 0, 55, 56, 0
    for mem, dram in ((9, 55), (54, 55), (10, 9)):
        yield 0, mem, dram, 0, 0, 56, 0
    for successor, placements in (
        (1, ((0, 0), (9, 0), (12, 0), (15, 0), (0, 9), (9, 10), (10, 9))),
        (0, ((0, 0), (9, 0), (0, 9))),
    ):
        for mem, dram in placements:
            yield successor, mem, dram, 0, 0, 0, 20
    yield 1, 0, 0, 0, 0, 0, 0


PLANS = tuple(plans())
PER_VISIT = len(WIDTHS) * len(PLANS)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (
            1510, 57, 0, "SWA1"):
        raise ValueError("expected the #1510 SWA1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWA1 header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"], h["words"]) != (
            0x53574131, 1, 2 * PER_VISIT, ENTRY.size, PER_VISIT, WORDS):
        raise ValueError("unexpected SWA1 format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError("invalid SWA1 packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values[:len(ROW)], strict=True))
        row.update(zip(EXTRA, values[-len(EXTRA):], strict=True))
        visit, arm = divmod(i, PER_VISIT)
        if visit:
            arm = PER_VISIT - 1 - arm
        width, plan = divmod(arm, len(PLANS))
        if (row["visit"], row["arm"], row["width"], row["gap"], row["second_addresses"],
                row["third_stage"], row["third_offer"], row["observer"], row["cut"],
                row["second_offer"], *(row[k] for k in EXTRA)) != (
                visit, arm, WIDTHS[width], 8, 3, 0, 0, 0, 0, *PLANS[plan]):
            raise ValueError(f"wrong SWA1 reciprocal order at row {i + 1}")
        row["ram"] = [list(values[offset:offset + WORDS]) for offset in
                      range(len(ROW), len(ROW) + 3 * WORDS, WORDS)]
        row["destinations"] = describe(row["ram"], row["width"])
        if row["release_hi"]:
            row["release"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
        if row["tap_hi"] and row["negative_hi"]:
            row["irq_from_release"] = interval(
                row["negative_lo"], row["tap_hi"], row["release_lo"], row["release_hi"])
        rows.append(row)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=contrasts(rows))


def key(row):
    return tuple(row[k] for k in ("visit", "width", "second_offer", *EXTRA))


def contrasts(rows):
    cohorts = {key(r): r for r in rows if not r["errors"] and "irq_from_release" in r}
    comparisons = []
    for r in cohorts.values():
        visit, width, second, mem, dram, rewrite_mem, rewrite_dram, wr_len, mark = key(r)
        controls = []
        if mark and (mem or dram):
            controls.append(("stage_minus_sham_marker", (visit, width, second, 0, 0, 0, 0, 0, mark)))
        if mark and second and not (mem and dram):
            controls.append(("active_minus_inert_successor", (visit, width, 0, mem, dram, 0, 0, 0, mark)))
        if wr_len and (mem, dram) != (54, 55):
            controls.append(("stage_minus_settled", (visit, width, second, 54, 55, 0, 0, wr_len, 0)))
        if wr_len and (rewrite_mem or rewrite_dram):
            controls.append(("rewrite_minus_early_pair", (visit, width, second, mem, dram, 0, 0, wr_len, 0)))
        if second and wr_len and not rewrite_mem and not rewrite_dram:
            controls.append(("active_minus_inert_successor", (visit, width, 0, mem, dram, 0, 0, wr_len, 0)))
        for label, reference in controls:
            other = cohorts.get(reference)
            if other is None:
                continue
            comparisons.append(dict(
                contrast=label, visit=visit, width=width, arms=[r["arm"], other["arm"]],
                release=shared(r["release"], other["release"]),
                same_ri_before=r["ri_before"] == other["ri_before"],
                irq_delta=delta(r["irq_from_release"], other["irq_from_release"]),
                same_windows=[a == b for a, b in zip(r["ram"], other["ram"], strict=True)],
            ))
    return comparisons


def check(data):
    failed = [(r["visit"], r["arm"], hex(r["errors"])) for r in data["rows"] if r["errors"]]
    if data["flags"] or data["complete"] != data["count"] or failed:
        raise ValueError(f"SWA1 {data['complete']}/{data['count']} with flags {data['flags']:#x}, errors {failed[:12]}")
    fields = (
        "first_rdram second_rdram third_rdram first_local second_local third_local second_bytes third_bytes "
        "dpc line vi_control vi_origin vi_h vi_v vi_width vi_x vi_y first_offer save_pc break_pc"
    ).split()
    if tuple(data[k] for k in fields) != (
            0x470000, 0x470200, 0x470400, 0x200, 0x400, 0x600, 88, 32,
            0x500000, 192, 0x13016, data["scan"], 0, 0x002501ff, 320, 512, 1024, 0x5f0, 0x780, 0x784):
        raise ValueError("SWA1 placement or beam differs")
    for r in data["rows"]:
        check_payload = (r["mem_slot"], r["dram_slot"]) in ((0, 0), (54, 55))
        expected = ("complete", "complete" if r["second_offer"] else "old", "complete" if r["length_slot"] else "old")
        actual = tuple(window["tags"] for window in r["destinations"].values())
        if (r["guards"] or r["status"] & 15 != 3 or r["pc"] != data["break_pc"] + 4 or
                r["dpc_current"] != data["dpc"] or r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or
                r["beam"] & 0x3fe != data["line"] or r["local_value"] != 0x6ce2 or
                r["ri_before"] & r["ri_after"] & 0x20000 == 0 or r["tap_value"] & 0x400 == 0 or
                "irq_from_release" not in r or (check_payload and actual != expected)):
            raise ValueError(f"SWA1 guard mismatch in visit {r['visit']} arm {r['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
