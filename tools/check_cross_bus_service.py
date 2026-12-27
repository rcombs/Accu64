#!/usr/bin/env python3
"""Decode CPU, PI and independent RSP observations from CBS1."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed

HEAD = """
magic version profile expected count flags stride elapsed origin code release_pc
write_pc read_pc rsp_entry rsp_offer_pc rsp_tap_pc rsp_break_pc pi_word0 pi_word1
mi_version initial_ri final_ri cart_signature usb_status hardware_revision
firmware firmware_revision
""".split()
STATE = "pi_dram pi_cart pi_status lat pwd pgs rls mask vi_control vi_h vi_v".split()
PLAN = "endpoint command rsp tap placement pre post cmd_age read_age probe".split()
ROW = """
reverse flags ri_after beam_before beam_after pi_lat before_pi_cart
dpc_start dpc_end dpc_current dpc_status mi mask sp_status sp_dram sp_local tap_value
local0 local1 ram0 ram1 pi_status pi_dram pi_cart pi_data0 pi_data1 ack_mi
pi_last_lo pi_last_hi pi_first_lo pi_first_hi
""".split()
STEP = "age op address data lo hi value cause_before cause_after reserved".split()
SAMPLE = """
origin phase step_count prime edge_lo edge_hi ri prime_lo prime_hi prime_value
release_a release_b release_c release_hi irq_lo irq_hi done
""".split()
HEADER = Struct(f">{len(HEAD) + 2 * len(STATE)}I")
RECORD = Struct(f">{len(PLAN) + len(ROW) + 3 * len(STEP) + len(SAMPLE)}I")
ENDPOINTS = ("dry", "mi-version", "cart", "slow-cart", "pi-dma", "slow-pi-dma", "sp-backing")
COMMANDS = ("sham", "cpu-end", "cpu-freeze", "cpu-mi")
RSP = ("parked", "rsp-end", "sp-in", "sp-out")
TAPS = ("dpc-end", "local", "busy")
PROBES = ("none", "pi-status", "pi-data", "mi-pi")


def bounds(lo, hi, release):
    return [signed(lo - release), signed(hi - release)]


def relative_edge(lo, hi, row):
    return [signed(lo - row["edge_hi"]), signed(hi - row["edge_lo"])]


def decode(raw):
    words = HEADER.unpack_from(raw)
    head = dict(zip(HEAD, words[:len(HEAD)], strict=True))
    head["saved"] = dict(zip(STATE, words[len(HEAD):len(HEAD) + len(STATE)], strict=True))
    head["restored"] = dict(zip(STATE, words[-len(STATE):], strict=True))
    if (head["magic"], head["version"], head["stride"]) != (0x43425331, 1, RECORD.size):
        raise ValueError("Invalid CBS1 header")
    if len(raw) != HEADER.size + head["count"] * RECORD.size:
        raise ValueError("Unexpected CBS1 packet length")
    rows = []
    start = len(PLAN) + len(ROW)
    for words in RECORD.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(PLAN + ROW, words[:start], strict=True))
        row.update(zip(SAMPLE, words[-len(SAMPLE):], strict=True))
        row["path"] = ENDPOINTS[row["endpoint"]]
        row["cpu_command"] = COMMANDS[row["command"]]
        row["rsp_offer"] = RSP[row["rsp"]]
        row["rsp_tap"] = TAPS[row["tap"]]
        row["probe_name"] = PROBES[row["probe"]]
        row["steps"] = []
        release = row["release_c"]
        row["ri_release"] = relative_edge(release, row["release_hi"], row)
        for idx in range(row["step_count"]):
            off = start + idx * len(STEP)
            s = dict(zip(STEP, words[off:off + len(STEP)], strict=True))
            s["from_release"] = bounds(s["lo"], s["hi"], release)
            s["opening_ri"] = relative_edge(s["lo"], s["lo"], row)
            s["duration"] = signed(s["hi"] - s["lo"])
            s["command_cpu_issue"] = s["op"] == 0
            s["rsp_done_before"] = bool(s["cause_before"] & 0x400)
            s["rsp_done_after"] = bool(s["cause_after"] & 0x400)
            row["steps"].append(s)
        if row["done"]:
            row["read"] = row["steps"][-1]
            before = [s["lo"] for s in row["steps"] if s["rsp_done_before"]]
            after = [((s["hi"] + 2) & 0xffffffff) for s in row["steps"] if s["rsp_done_after"]]
            latest = min([row["irq_hi"], *before, *after], key=lambda x: signed(x - release))
            negative = [s["hi"] for s in row["steps"] if not s["rsp_done_after"]]
            negative += [s["lo"] - 2 for s in row["steps"] if not s["rsp_done_before"]]
            if row["irq_lo"]:
                negative.append(row["irq_lo"])
            earliest = max([release, *negative], key=lambda x: signed(x - release))
            row["rsp_break_aperture"] = bounds(earliest, latest, release)
            row["read_minus_break"] = difference(row["read"]["from_release"], row["rsp_break_aperture"])
            if row["rsp_tap"] == "dpc-end":
                row["end_visible_at_rsp_tap"] = row["tap_value"] == row["dpc_start"]
            # Three scalar setup instructions and three issued slots
            # per loop. A stall can only move the offer later.
            row["rsp_offer_floor"] = (3 + 3 * row["pre"]) * 3 // 4 - 1
            if row["rsp_offer"] == "rsp-end" and row["path"] in ("cart", "slow-cart"):
                row["private_end_during_scalar_read"] = (
                    row["rsp_offer_floor"] > row["read"]["from_release"][0] and
                    row["end_visible_at_rsp_tap"] and row["read"]["rsp_done_after"])
            if row["cpu_command"] == "cpu-end" and row["probe_name"] == "pi-status":
                row["end_visible_before_busy_sample"] = (
                    row["read"]["rsp_done_before"] and row["end_visible_at_rsp_tap"] and
                    bool(row["read"]["value"] & 1))
            if row["pi_first_hi"]:
                row["pi_irq_positive"] = bounds(row["pi_first_lo"], row["pi_first_hi"], release)
                row["pi_irq_transition"] = (
                    bounds(row["pi_last_lo"], row["pi_first_hi"], release) if row["pi_last_hi"] else None)
        rows.append(row)
    return head, rows


def matched(rows, varying, control):
    fields = [f for f in PLAN if f != varying]
    cells = defaultdict(dict)
    for row in rows:
        if row["flags"] or not row["done"]:
            continue
        key = tuple(row[k] for k in ("reverse", "phase", *fields))
        cells[key][row[varying]] = row
    contrasts = []
    for key, choices in cells.items():
        if control not in choices:
            continue
        a = choices[control]
        for mode, b in choices.items():
            if mode == control:
                continue
            contrasts.append(dict(key=key, mode=mode,
                                  same_bank=a["ri"] == b["ri"],
                                  opening_overlap=intersection(a["read"]["opening_ri"], b["read"]["opening_ri"]),
                                  read_delta=b["read"]["duration"] - a["read"]["duration"],
                                  break_delta=difference(b["rsp_break_aperture"], a["rsp_break_aperture"]),
                                  pi_terminal_delta=difference(b.get("pi_irq_transition"),
                                                               a.get("pi_irq_transition")),
                                  values=[a["read"]["value"], b["read"]["value"]],
                                  taps=[a["tap_value"], b["tap_value"]]))
    return contrasts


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
    print(json.dumps(dict(header=head, rows=rows, commands=matched(rows, "command", 0),
                          rsp=matched(rows, "rsp", 0), placement=matched(rows, "placement", 0)), indent=2))
    if args.check and (head["flags"] or head["count"] != head["expected"] or not rows or
                       any(r["flags"] or not r["done"] for r in rows)):
        parser.exit(1, "CBS1 did not pass the guest checks\n")


if __name__ == "__main__":
    main()
