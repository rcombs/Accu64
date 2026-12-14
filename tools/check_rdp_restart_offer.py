#!/usr/bin/env python3
"""Decode RDO1 release, START, END and independent retirement observations."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_fullsync_producer import difference, edge
from check_rdp_short_fullsync import DEVICES
from check_rdp_short_tmem import read, relative, state

HEADER = Struct(">19I")
ROW = Struct(">72I")
PRODUCERS = ("cpu-start", "cpu-start-sham-break", "rsp-start-break")
AGES = (
    ("end", (0, 1, 2, 3, 8, 12, 20, 36)),
    ("current", (0, 3, 8, 12, 16, 20, 24, 32, 48, 96)),
    ("dpc-status", (8, 20, 36, 48, 56, 64, 72, 88, 104, 240)),
    ("signals", (0, 1, 2, 3, 8, 10, 12, 16, 20, 30)),
    ("sp-status", (0, 16, 24, 32, 40, 56, 64, 96, 240)),
    ("mi-sp", (0, 16, 24, 32, 40, 48, 56, 72, 96, 240)),
    ("mi-dp", (0, 24, 32, 40, 48, 52, 56, 60, 68, 72, 88, 104, 240)),
)
OBSERVERS = tuple(name for name, _ in AGES) + ("rsp-current",)
TAPS = tuple((i, age, 0) for i, (_, ages) in enumerate(AGES) for age in ages) + (
    (7, 128, 2), (7, 128, 8), (7, 128, 16),
)
MI_SP, MI_DP, PIPE_BUSY, HALT_BROKE = 1, 0x20, 0x20, 3
GUARD = 0x735AC36D


def schedule():
    visit_length = len(PRODUCERS) * 2 * len(TAPS)
    for visit in range(2):
        order = range(visit_length) if not visit else reversed(range(visit_length))
        for i in order:
            cell, tap = divmod(i, len(TAPS))
            producer, irq = divmod(cell, 2)
            yield visit, producer, irq, *TAPS[tap]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short RDO1 header")
    (magic, stride, total, complete, flags, base, code, plan, control, hstart, vstart,
     cpu_write, cpu_lw, sp_start, sp_first_break, sp_pre, sp_end, sp_post, sp_break) = HEADER.unpack_from(raw)
    layout = list(schedule())
    if ((magic, stride, total) != (0x52444F31, ROW.size, len(layout)) or
            len(raw) != HEADER.size + total * stride or complete > total):
        raise ValueError("Unexpected RDO1 packet layout")
    rows = []
    for i, expected in enumerate(layout[:complete]):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        if w[:6] != expected:
            raise ValueError(f"Unexpected RDO1 arm {i}")
        visit, producer, irq, obs, age, slot, faults = w[:7]
        first, dispatch = w[7:9], w[17:19]
        clock, tap = read(w[19:22], dispatch), read(w[22:25], dispatch)
        first_break = read(w[9:12], first)
        first_ack = read(w[14:17], first)
        rows.append(dict(
            index=i, visit=visit, producer=PRODUCERS[producer], irq=bool(irq),
            observer=OBSERVERS[obs], age=age, rsp_slot=slot, flags=faults,
            first_release=first, first_break=first_break, first_pc=w[12], first_mi=w[13], first_ack=first_ack,
            release=dispatch, clock=clock, tap=tap, launch=relative(dispatch, clock["count"]) if clock else None,
            old_start=w[25], old_end=w[26], old_current=w[27], start_status=w[28], prior_current=w[29],
            settled=state(w[30:37], dispatch), final_start=w[37], final_end=w[38], final_pc=w[39],
            final_ack=read(w[40:43], dispatch),
            before=dict(zip(DEVICES, w[43:49], strict=True)), after=dict(zip(DEVICES, w[49:55], strict=True)),
            beam=w[55:57], sp_mem=(w[57], w[59]), sp_dram=(w[58], w[60]),
            local_word=w[61], local_guard=w[62], first_guard=w[63], words=list(w[64:72]),
        ))
    return dict(sha256=sha256(raw).hexdigest(), total=total, complete=complete, flags=flags,
                base=base, code=code, plan=plan, vi=[control, hstart, vstart],
                cpu_write=cpu_write, cpu_lw=cpu_lw,
                rsp_pcs=[sp_start, sp_first_break, sp_pre, sp_end, sp_post, sp_break], rows=rows)


def intersection(windows):
    lo = max(a for a, _ in windows)
    hi = min(b for _, b in windows)
    return [lo, hi] if lo <= hi else None


def observations(p):
    groups = defaultdict(lambda: defaultdict(list))
    for r in p["rows"]:
        if r["tap"] and not r["flags"]:
            groups[r["visit"], r["producer"], r["irq"]][r["observer"]].append(r)
    events = (
        ("end", "end", lambda r: r["tap"]["value"] == p["base"] + 8),
        ("terminal", "current", lambda r: r["tap"]["value"] == p["base"] + 8),
        ("sig0", "signals", lambda r: bool(r["tap"]["value"] & 0x80)),
        ("sig1", "signals", lambda r: bool(r["tap"]["value"] & 0x100)),
        ("halt", "sp-status", lambda r: bool(r["tap"]["value"] & 1)),
        ("broke", "sp-status", lambda r: bool(r["tap"]["value"] & 2)),
        ("mi_sp", "mi-sp", lambda r: bool(r["tap"]["value"] & MI_SP)),
        ("mi_dp", "mi-dp", lambda r: bool(r["tap"]["value"] & MI_DP)),
    )
    for key, obs in groups.items():
        rows = [r for by_obs in obs.values() for r in by_obs]
        edges = {name: edge(obs[observer], predicate) for name, observer, predicate in events if obs[observer]}
        status = obs["dpc-status"]
        busy = [r for r in status if r["tap"]["value"] & PIPE_BUSY]
        if busy:
            last_busy = max(r["age"] for r in busy)
            tail = [r for r in status if r["age"] >= last_busy]
            edges["pipe_cleared"] = edge(tail, lambda r: not r["tap"]["value"] & PIPE_BUSY)
        end = edges["end"]["window"] if "end" in edges else [None, None]
        yield dict(cohort=key, release_from_idle_clock=intersection([r["launch"] for r in rows]),
                   old_current=sorted({r["old_current"] for r in rows}), release_edges=edges,
                   end_signal_bounds=[edges.get("sig0", {}).get("window", [None, None])[0],
                                      edges.get("sig1", {}).get("window", [None, None])[1]],
                   from_end_echo={name: difference(data["window"], end) for name, data in edges.items()
                                  if name in ("terminal", "pipe_cleared", "halt", "broke", "mi_sp", "mi_dp")},
                   cpu_sample_issue_from_end_echo=[
                       dict(row=r["index"], observer=r["observer"], value=r["tap"]["value"],
                            issue=difference(r["tap"]["issue"], end),
                            returned=difference(r["tap"]["age"], end))
                       for r in rows
                   ],
                   rsp_current=[dict(slot=r["rsp_slot"], value=r["local_word"]) for r in obs["rsp-current"]])


def timing(p):
    producer, observer = [], []
    for group in observations(p):
        signal = group["release_edges"].get("sig1")
        if signal:
            lo, hi = signal["window"]
            value = hi if hi is not None else lo
            producer.append(dict(cohort=group["cohort"], first_return=value, band=[24, 30],
                                 matched=value is not None and 24 <= value <= 30))
    for r in p["rows"]:
        if r["observer"] in ("end", "current", "dpc-status") and r["tap"]:
            lo, hi = r["tap"]["count"]
            width = relative([hi, hi], [lo, lo])[0]
            observer.append(dict(row=r["index"], register=r["observer"], width=width,
                                 band=[11, 16], matched=11 <= width <= 16))
    return dict(producer=producer, observer=observer)


def check(p):
    if p["flags"] or p["complete"] != p["total"] or any(r["flags"] for r in p["rows"]):
        raise ValueError(f"RDO1 guest flags {p['flags']:#x} at {p['complete']}/{p['total']} visits")
    if (p["base"], p["code"], p["plan"], p["cpu_write"], p["cpu_lw"], p["vi"], p["rsp_pcs"]) != (
            0x1A30C0, 0x801A6000, 0x801A6400, 0x801A60A4, 0x801A60E4, [0, 0, 0x03FF0000],
            [0x628, 0x630, 0x534, 0x538, 0x53C, 0x594]):
        raise ValueError("RDO1 sampled layout or stopped VI state")
    for r in p["rows"]:
        first = r["producer"] != "cpu-start"
        irq = MI_SP if r["irq"] else 0
        if (r["old_start"] != p["base"] or r["old_end"] != r["prior_current"]
                or r["words"] != [0xE9000000, 0, 0, 0, 0, 0, 0, GUARD]
                or r["local_guard"] != GUARD or r["first_guard"] != GUARD
                or r["settled"]["mi"] & (MI_SP | MI_DP) != irq | MI_DP
                or r["final_ack"]["value"] & (MI_SP | MI_DP)
                or bool(r["first_break"]) != first or bool(r["first_ack"]) != first
                or (first and (r["first_break"]["value"] & HALT_BROKE != HALT_BROKE
                               or r["first_mi"] & (MI_SP | MI_DP) != irq
                               or r["first_ack"]["value"] & (MI_SP | MI_DP)))):
            raise ValueError(f"RDO1 witness at row {r['index']}")
    for cohort in observations(p):
        if not cohort["release_from_idle_clock"] or len(cohort["old_current"]) != 1:
            raise ValueError(f"RDO1 launch pairing for {cohort['cohort']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["cohorts"] = list(observations(p))
    p["timing"] = timing(p)
    print(json.dumps(p, indent=2))
    if args.check:
        check(p)


if __name__ == "__main__":
    main()
