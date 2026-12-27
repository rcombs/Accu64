#!/usr/bin/env python3
"""Decode sparse PI PIO/DMA crossover visits and retained destination data."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed

FIELDS = """
magic version profile expected count flags stride elapsed origin code source_pc offer_pc read_pc
status_pc terminal_pc asset within_source cross_source pio_source pio_word mi_version initial_ri
final_ri destination bytes busy_at_entry cart_signature usb_status hardware_revision firmware
firmware_revision
""".split()
STATE = "dram cart status lat pwd pgs rls mask vi_control vi_h vi_v".split()
ROW = """
geometry active kind known age reverse flags beam_before beam_after ri_after pi_status pi_cart
pi_dram mi ack_status ack_mi mismatches guards terminal_lo terminal_hi
""".split()
ROWS = {1: ROW, 2: ROW[:-2] + ["primer_address", "primer_word"] + ROW[-2:]}
CLOCK = """
origin phase age target op active cart ri_lo ri_hi bank setup_lo setup_hi
offer_a offer_b offer_c offer_close open_a open_b open_c close_a close_b close_c value
status_lo status_hi status_value irq_last_lo irq_last_hi irq_lo irq_hi mi done
""".split()
HEADER = Struct(f">{len(FIELDS) + 2 * len(STATE)}I")
KINDS = ("unprobed", "count", "register", "pio", "pio-status", "status", "cursor", "first", "last", "pio-alt")
PIO_KINDS = ("pio", "pio-status", "pio-alt")
GEOMETRY = ("within-page", "cross-page")
OLD = 0x621D930B


def pattern(address, asset):
    i = (address - asset) // 2

    def halfword(index):
        return ((index * 0x9E37) ^ (index >> 3) ^ 0x4567) & 0xFFFF

    return (halfword(i) << 16) | halfword(i + 1)


def relative(lo, hi, base):
    return [signed(lo - base), signed(hi - base)]


def decode(raw):
    words = HEADER.unpack_from(raw)
    head = dict(zip(FIELDS, words[:len(FIELDS)], strict=True))
    head["saved"] = dict(zip(STATE, words[len(FIELDS):len(FIELDS) + len(STATE)], strict=True))
    head["restored"] = dict(zip(STATE, words[-len(STATE):], strict=True))
    if head["magic"] != 0x50424331 or head["version"] not in ROWS:
        raise ValueError("Invalid PBC1 header")
    row_fields = ROWS[head["version"]]
    record = Struct(f">{len(row_fields) + len(CLOCK) + 34}I")
    if head["stride"] != record.size or len(raw) != HEADER.size + head["count"] * record.size:
        raise ValueError("Unexpected PBC1 packet length")
    rows = []
    for words in record.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(row_fields, words[:len(row_fields)], strict=True))
        row["age"] = signed(row["age"])
        row["c"] = c = dict(zip(CLOCK, words[len(row_fields):len(row_fields) + len(CLOCK)], strict=True))
        row["destination"] = list(words[-34:])
        row["visit"] = KINDS[row["kind"]]
        row["placement"] = GEOMETRY[row["geometry"]]
        row["pi_error"] = bool(row["pi_status"] & 4)
        if c["done"]:
            offer = c["offer_c"]
            row["offer_ri_aperture"] = [signed(offer - c["ri_hi"]), signed(c["offer_close"] - c["ri_lo"])]
            row["irq_aperture"] = relative(c["irq_last_lo"], c["irq_hi"], offer) if c["irq_last_hi"] and c["irq_hi"] else None
            row["irq_positive"] = relative(c["irq_lo"], c["irq_hi"], offer) if c["irq_hi"] else None
            if c["op"]:
                row["cpu_aperture"] = relative(c["open_c"], c["close_a"], offer)
                open_half = signed(c["open_b"] - c["open_a"]) - 1
                close_half = signed(c["close_b"] - c["close_a"]) - 1
                row["cpu_open_half"] = open_half
                row["cpu_close_half"] = close_half
                row["cpu_clocks"] = 2 * signed(c["close_a"] - c["open_c"]) + close_half - open_half
            if c["op"] == 3:
                row["post_pio_aperture"] = relative(c["status_lo"], c["status_hi"], offer)
        if row["visit"] in PIO_KINDS:
            row["alias_addresses"] = [addr for addr in range(c["cart"], c["cart"] + head["bytes"] - 2, 2)
                                      if pattern(addr, head["asset"]) == c["value"]]
            row["value_class"] = ("requested" if c["value"] == head["pio_word"] else
                                  "primer" if c["value"] == row.get("primer_word") else
                                  "dma-source" if row["alias_addresses"] else "other")
        if row["visit"] in ("first", "last"):
            address = c["cart"] if row["visit"] == "first" else c["cart"] + head["bytes"] - 4
            row["value_class"] = ("old" if c["value"] == OLD else
                                  "committed" if c["value"] == pattern(address, head["asset"]) else "other")
        rows.append(row)
    return head, rows


def comparisons(rows):
    cells = defaultdict(dict)
    unprobed = {}
    parked = {}
    for r in rows:
        if r["flags"] or not r["c"]["done"]:
            continue
        cohort = r["reverse"], r["c"]["phase"], r["geometry"]
        if r["visit"] == "unprobed":
            unprobed[cohort] = r
        elif not r["active"]:
            parked[(*cohort, r["visit"])] = r
        else:
            cells[(*cohort, r["age"])][r["visit"]] = r
    pairs = []
    for key, cell in cells.items():
        reference = unprobed.get(key[:3])
        for name, r in cell.items():
            control = cell.get("count")
            control_key = key
            if control is None and name in ("first", "last", "cursor", "status"):
                control = reference
                control_key = (*key[:3], 0)
            if name == "count" or control is None:
                continue
            pair = dict(key=key, visit=name, control_key=control_key, control=control["visit"],
                        common_offer=intersection(r["offer_ri_aperture"], control["offer_ri_aperture"]),
                        same_bank=r["c"]["bank"] == control["c"]["bank"],
                        opening_delta=difference(r["cpu_aperture"], control.get("cpu_aperture")),
                        irq_delta=difference(r["irq_aperture"], control["irq_aperture"]),
                        status=r["pi_status"], value=r["c"]["value"])
            if control["visit"] == "count":
                pair["duration_delta_cpu_clocks"] = r["cpu_clocks"] - control["cpu_clocks"]
            solo = parked.get((*key[:3], "pio-alt" if name == "pio-alt" else "pio"))
            if solo and name in PIO_KINDS:
                pair["parked_duration_delta_cpu_clocks"] = r["cpu_clocks"] - solo["cpu_clocks"]
            if reference:
                pair["unprobed_irq_delta"] = difference(r["irq_aperture"], reference["irq_aperture"])
                pair["unprobed_common_offer"] = intersection(r["offer_ri_aperture"], reference["offer_ri_aperture"])
            if name == "pio-alt" and "pio" in cell:
                ordinary = cell["pio"]
                pair["primer_comparison"] = dict(
                    addresses=[ordinary["primer_address"], r["primer_address"]],
                    seeds=[ordinary["primer_word"], r["primer_word"]],
                    results=[ordinary["c"]["value"], r["c"]["value"]],
                    common_offer=intersection(r["offer_ri_aperture"], ordinary["offer_ri_aperture"]),
                    duration_delta_cpu_clocks=r["cpu_clocks"] - ordinary["cpu_clocks"],
                    irq_delta=difference(r["irq_aperture"], ordinary["irq_aperture"]),
                )
            pairs.append(pair)
    return pairs


def publication(rows):
    cells = defaultdict(list)
    for r in rows:
        if (not r["flags"] and r["c"]["done"] and r["visit"] in ("first", "last")
                and r["value_class"] in ("old", "committed")):
            cells[r["reverse"], r["c"]["phase"], r["geometry"], r["visit"]].append(r)
    edges = []
    for key, visits in cells.items():
        old = max((r["cpu_aperture"][0] for r in visits if r["value_class"] == "old"), default=None)
        new = min((r["cpu_aperture"][1] for r in visits if r["value_class"] == "committed"), default=None)
        edges.append(dict(key=key, aperture=[old, new], inverted=old is not None and new is not None and old > new))
    return edges


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode as mailbox
        _, raw = mailbox(raw)
    head, rows = decode(raw)
    print(json.dumps(dict(header=head, rows=rows, comparisons=comparisons(rows), publication=publication(rows)), indent=2))
    if args.check and (head["flags"] or head["count"] != head["expected"] or not rows or
                       any(r["flags"] or not r["c"]["done"] for r in rows)):
        parser.exit(1, "PBC1 did not pass the guest checks\n")


if __name__ == "__main__":
    main()
