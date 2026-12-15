#!/usr/bin/env python3
"""Decode IFR1 and compute signed CPU and RDP effects within each reciprocal visit."""

import argparse
import json
from pathlib import Path
from statistics import median
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed errors count stride list color depth texture scan sampler live "
    "launch phase poll step near_base far_base slots"
).split()
ROW = (
    "visit schedule mode region draw errors command_hash command_bytes color_hash depth_hash "
    "pixels guards ri_before ri_after sp_before sp_after dpc_start dpc_end dpc_current dpc_status "
    "pending ack vi_control vi_origin vi_width h_start v_start"
).split()
LIVE = (
    "start end draw_input age count step i d seed_i seed_d dirty reserved previous beam edge_lo "
    "edge_hi offer_lo offer_hi done reserved2"
).split()
CUT = "gate current_lo current current_hi mi_lo mi mi_hi beam status close".split()
EDGE = "prior_lo prior_value prior_hi first_lo first_value first_hi beam close".split()
SLOT = "gate open close data pre_i pre_d post_i post_d backing beam_lo beam beam_hi".split()
MODES = ("resident", "i-miss", "clean-d", "dirty-d")
CUTS = ("opening", "initial", "pre-request", "post-request", "recovery")


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def interval(lo, hi, anchor_lo, anchor_hi):
    return [signed(lo, anchor_hi), signed(hi, anchor_lo)]


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def meets(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def words(payload, offset, count):
    return struct.unpack_from(f">{count}I", payload, offset)


def endpoint(row, name, mask, target):
    raw = row[name + "_tail"]
    probe = "current" if name == "terminal" else "mi"
    readings = [(cut[probe + "_lo"], cut[probe + "_hi"], cut[probe])
                for cut in row["cuts"] if cut[probe + "_hi"]]
    if raw["prior_hi"]:
        readings.append((raw["prior_lo"], raw["prior_hi"], raw["prior_value"]))
    if raw["first_hi"]:
        readings.append((raw["first_lo"], raw["first_hi"], raw["first_value"]))
    last = row["offer_lo"]
    for lo, hi, value in readings:
        if value & mask == target:
            return interval(last, hi, row["offer_lo"], row["offer_hi"])
        last = lo
    return None


def decode(payload):
    if payload.startswith(b"ASMB"):
        mailbox, payload = decode_mailbox(payload)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 24, 0):
            raise ValueError("expected a #1510 Isolated CPU fills mailbox")
    if len(payload) < 80:
        raise ValueError("short IFR1 header")
    header = dict(zip(HEADER, words(payload, 0, len(HEADER))))
    if (header["magic"], header["version"], header["count"], header["stride"], header["slots"]) != (
            0x49465231, 1, 160, 460, 32):
        raise ValueError("unsupported IFR1 header")
    if header["completed"] > header["count"]:
        raise ValueError("IFR1 visit count exceeds the matrix size")
    decoded = []
    offset = 80
    for index in range(header["completed"]):
        values = words(payload, offset, 115)
        offset += 460
        row = dict(zip(ROW, values))
        visit, position = divmod(index, 80)
        position = 79 - position if visit else position
        if tuple(row[key] for key in ("visit", "schedule", "region", "draw", "mode")) != (
                visit, position // 16, position // 8 % 2, position // 4 % 2, position % 4):
            raise ValueError(f"unexpected IFR1 cohort in row {index}")
        live = values[len(ROW):]
        row.update(zip(LIVE, live))
        row["cuts"] = [dict(zip(CUT, live[off:off + 10])) for off in range(20, 70, 10)]
        row["terminal_tail"] = dict(zip(EDGE, live[70:78]))
        row["irq_tail"] = dict(zip(EDGE, live[78:86]))
        count = (1, 1, 1, 2, 32)[row["schedule"]]
        done = row["done"]
        if row["count"] not in (0, count) or done > row["count"] or (not row["errors"] and done != count):
            raise ValueError(f"invalid IFR1 work count on row {index}")
        row["slots"] = [dict(zip(SLOT, words(payload, offset + slot * 48, 12))) for slot in range(done)]
        offset += count * 48
        row["elapsed"] = [signed(slot["close"], slot["open"]) for slot in row["slots"]]
        if row["elapsed"]:
            row["latency"] = dict(min=min(row["elapsed"]), median=median(row["elapsed"]),
                                  max=max(row["elapsed"]), total=sum(row["elapsed"]))
        row["phase"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["terminal"] = endpoint(row, "terminal", 0xffffff, row["end"])
        row["irq"] = endpoint(row, "irq", 0x20, 0x20)
        decoded.append(row)
    if offset != len(payload):
        raise ValueError("IFR1 packet size disagrees with the completed visits")
    return header, decoded


def compare(rows):
    lookup = {tuple(r[name] for name in ("visit", "schedule", "region", "draw", "mode")): r
              for r in rows if not r["errors"]}
    groups = []
    for key, row in lookup.items():
        visit, schedule, region, draw, mode = key
        if not mode:
            continue
        control = lookup.get((visit, schedule, region, draw, 0))
        if control is None:
            continue
        match_launch = row["beam"] == control["beam"] and meets(row["phase"], control["phase"])
        cpu = []
        for i, (a, b) in enumerate(zip(row["slots"], control["slots"])):
            age_a = interval(a["open"], a["open"], row["edge_lo"], row["edge_hi"])
            age_b = interval(b["open"], b["open"], control["edge_lo"], control["edge_hi"])
            cpu.append(dict(slot=i, opening=age_a, control_opening=age_b, intersect=meets(age_a, age_b),
                            beam_match=(a["beam"] == b["beam"]) if a["beam_hi"] and b["beam_hi"] else None,
                            signed_count=row["elapsed"][i] - control["elapsed"][i]))
        cuts = []
        for name, a, b in zip(CUTS, row["cuts"], control["cuts"], strict=True):
            age_a = interval(a["current_lo"], a["current_hi"], row["offer_lo"], row["offer_hi"])
            age_b = interval(b["current_lo"], b["current_hi"], control["offer_lo"], control["offer_hi"])
            cuts.append(dict(name=name, aperture=age_a, control_aperture=age_b, intersect=meets(age_a, age_b),
                             signed_bytes=a["current"] - b["current"]))
        isolated = {}
        if draw:
            nop = lookup.get((visit, schedule, region, 0, mode))
            nop_control = lookup.get((visit, schedule, region, 0, 0))
            if nop is not None and nop_control is not None:
                isolated["nop_first"] = nop["elapsed"][0] - nop_control["elapsed"][0]
                isolated["live_first_minus_nop"] = cpu[0]["signed_count"] - isolated["nop_first"]
                isolated["nop_total"] = sum(nop["elapsed"]) - sum(nop_control["elapsed"])
                isolated["live_total_minus_nop"] = sum(s["signed_count"] for s in cpu) - isolated["nop_total"]
                quartet = (row, control, nop, nop_control)
                openings = [interval(r["slots"][0]["open"], r["slots"][0]["open"], r["edge_lo"], r["edge_hi"])
                            for r in quartet]
                isolated["four_offers_intersect"] = max(r["phase"][0] for r in quartet) <= min(
                    r["phase"][1] for r in quartet)
                isolated["four_openings_intersect"] = max(x[0] for x in openings) <= min(x[1] for x in openings)
        groups.append(dict(visit=visit, region=region, schedule=schedule, draw=draw, mode=MODES[mode],
                           match_launch=match_launch, cpu=cpu, cuts=cuts, **isolated,
                           ri_open_match=row["ri_before"] == control["ri_before"],
                           terminal=difference(row["terminal"], control["terminal"])
                           if row["terminal"] and control["terminal"] else None,
                           irq=difference(row["irq"], control["irq"])
                           if row["irq"] and control["irq"] else None))
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    results = []
    failed = False
    for path in args.packets:
        head, rows = decode(path.read_bytes())
        groups = compare(rows)
        clean = sum(not r["errors"] for r in rows)
        matched = sum(g["match_launch"] for g in groups)
        failed |= clean != head["count"] or bool(head["errors"])
        if args.json:
            results.append(dict(path=str(path), header=head, rows=rows, pairs=groups))
        else:
            print(f'{path}  {clean}/{head["count"]} clean visits, '
                  f'{matched}/{len(groups)} matched launch pairs, flags {head["errors"]:#x}')
    if args.json:
        print(json.dumps(results, indent=2))
    return int(failed and args.require_complete)


if __name__ == "__main__":
    raise SystemExit(main())
