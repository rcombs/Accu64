#!/usr/bin/env python3
"""Decode independent CPU/RSP one-qword FullSync observers."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_short_tmem import read, relative, state
from check_rdp_short_fullsync import DEVICES

HEADER = Struct(">17I")
ROW = Struct(">66I")
PRODUCERS = ("cpu", "rsp")
HISTORIES = ("idle", "drained")
COMMANDS = ("fullsync", "nop")
OBSERVERS = ("current", "status", "mi_dp", "end", "ack", "signals", "rsp_current", "rsp_status")
AGES = (0, 1, 2, 3, 8, 12, 16, 20, 24, 30, 36, 44, 52, 60, 68, 76, 88, 104, 128, 160)
NOP_AGES = (0, 24, 96)
SIGNAL_AGES = (0, 1, 2, 3, 8, 10, 12, 16, 20, 26, 36)
SLOTS = (2, 8, 16)
MI_DP = 0x20


def schedule():
    for visit in range(2):
        cells = range(8) if not visit else reversed(range(8))
        for cell in cells:
            producer, history, command = cell & 1, (cell >> 1) & 1, cell >> 2
            taps = [(obs, age, 0) for obs in range(4) for age in (NOP_AGES if command else AGES)]
            taps.append((4, 192, 0))
            if producer and not command:
                taps.extend((5, age, 0) for age in SIGNAL_AGES)
                taps.extend((obs, 128, slot) for obs in (6, 7) for slot in SLOTS)
            for obs, age, slot in taps if not visit else reversed(taps):
                yield visit, producer, history, command, obs, age, slot


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("Short RFO1 header")
    (magic, stride, total, complete, flags, base, code, plan, control, hstart, vstart,
     cpu_write, cpu_lw, sp_pre, sp_end, sp_post, sp_break) = HEADER.unpack_from(data)
    if ((magic, stride, total) != (0x52464F31, ROW.size, len(list(schedule()))) or
            len(data) != HEADER.size + total * stride or complete > total):
        raise ValueError("Unexpected RFO1 packet layout")
    rows = []
    for i, expected in enumerate(schedule()):
        if i >= complete:
            break
        w = ROW.unpack_from(data, HEADER.size + i * stride)
        if w[:7] != expected:
            raise ValueError(f"Unexpected RFO1 arm {i}")
        visit, producer, history, command, observer, age, slot, faults = w[:8]
        dispatch = list(w[8:10])
        clock, tap = read(w[10:13], dispatch), read(w[13:16], dispatch)
        before, after = state(w[16:23], dispatch), state(w[23:30], dispatch)
        ack, old_start, old_end, start, end, beam0, beam1 = w[32:39]
        devices_before = dict(zip(DEVICES, w[39:45], strict=True))
        devices_after = dict(zip(DEVICES, w[45:51], strict=True))
        sp_pc, local, guard, mem0, dram0, mem1, dram1 = w[51:58]
        rows.append(dict(index=i, visit=visit, producer=PRODUCERS[producer], history=HISTORIES[history],
                         command=COMMANDS[command], observer=OBSERVERS[observer], age=age,
                         rsp_slot_after_end=slot, flags=faults, dispatch=dispatch, clock=clock, tap=tap,
                         launch=relative(dispatch, clock["count"]) if clock else None,
                         before=before, after=after, ack=ack, ack_count=list(w[30:32]),
                         old_start=old_start, old_end=old_end, start=start, end=end, vi=[beam0, beam1],
                         devices_before=devices_before, devices_after=devices_after, sp_pc=sp_pc,
                         local_value=local, local_guard=guard, sp_mem=[mem0, mem1],
                         sp_dram=[dram0, dram1], words=list(w[58:66])))
    return dict(sha256=sha256(data).hexdigest(), total=total, complete=complete, flags=flags,
                base=base, code=code, plan=plan, vi=[control, hstart, vstart],
                cpu_write=cpu_write, cpu_lw=cpu_lw, rsp_pcs=[sp_pre, sp_end, sp_post, sp_break], rows=rows)


def difference(a, b):
    a0, a1 = a
    b0, b1 = b
    return [None if a0 is None or b1 is None else a0 - b1,
            None if a1 is None or b0 is None else a1 - b0]


def edge(rows, asserted):
    """Retain the latest negative opening and earliest positive response."""
    clear = max((r for r in rows if not asserted(r)), key=lambda r: r["tap"]["issue"][0], default=None)
    present = min((r for r in rows if asserted(r)), key=lambda r: r["tap"]["age"][1], default=None)
    later_clear = [r["index"] for r in rows if present and r["age"] > present["age"] and not asserted(r)]
    return dict(window=[clear["tap"]["issue"][0] if clear else None,
                        present["tap"]["age"][1] if present else None],
                clear_row=clear["index"] if clear else None, set_row=present["index"] if present else None,
                later_clear_rows=later_clear)


def observations(p):
    groups = defaultdict(lambda: defaultdict(list))
    for r in p["rows"]:
        if r["tap"] and not r["flags"]:
            key = (r["visit"], r["producer"], r["history"], r["command"])
            groups[key][r["observer"]].append(r)

    commands = {}
    events = {
        "end": ("end", lambda r: r["tap"]["value"] == p["base"] + 8),
        "fetch": ("current", lambda r: r["tap"]["value"] == p["base"] + 8),
        "irq": ("mi_dp", lambda r: bool(r["tap"]["value"] & MI_DP)),
        "before_end_signal": ("signals", lambda r: bool(r["tap"]["value"] & 0x80)),
        "after_end_signal": ("signals", lambda r: bool(r["tap"]["value"] & 0x100)),
    }
    for key, by_observer in groups.items():
        edges = {name: edge(by_observer[obs], predicate)
                 for name, (obs, predicate) in events.items() if by_observer[obs]}
        end = edges["end"]["window"] if "end" in edges else [None, None]
        bound = [max(0, end[0]) if end[0] is not None else 0, end[1]]
        # The CPU row apertures already allow for the entire store
        # bracket. For RSP rows, dispatch brackets clear-HALT instead.
        offer = [0, 0] if key[1] == "cpu" else bound
        taps = [r for obs in by_observer.values() for r in obs]
        launch = [max(r["launch"][0] for r in taps), min(r["launch"][1] for r in taps)]
        commands[key] = dict(
            cohort=key, edges=edges, end_echo=bound,
            dispatch_from_idle_clock=launch if launch[0] <= launch[1] else None,
            beam=sorted({r["vi"][0] for r in taps}),
            ri_before=sorted({r["devices_before"]["ri"] for r in taps}),
            from_offer={k: difference(edges[k]["window"], offer) for k in ("fetch", "irq") if k in edges},
            from_end_echo={k: difference(edges[k]["window"], bound) for k in ("fetch", "irq") if k in edges},
            offer_reference="cpu_write" if key[1] == "cpu" else "cpu_visible_end",
        )
    return commands


def comparisons(groups):
    for key, current in groups.items():
        visit, producer, history, command = key
        references = []
        if producer == "rsp":
            references.append((visit, "cpu", history, command))
        if history == "drained":
            references.append((visit, producer, "idle", command))
        for reference in references:
            if reference not in groups or command != "fullsync":
                continue
            control = groups[reference]
            a, b = (r["dispatch_from_idle_clock"] for r in (current, control))
            launch = [max(a[0], b[0]), min(a[1], b[1])] if a and b else None
            if launch and launch[0] > launch[1]:
                launch = None
            yield dict(cohort=key, control=reference, launch_overlap=launch,
                       beam_match=current["beam"] == control["beam"],
                       shared_ri=sorted(set(current["ri_before"]) & set(control["ri_before"])),
                       later_clear={event: bool(current["edges"][event]["later_clear_rows"] or
                                               control["edges"][event]["later_clear_rows"])
                                    for event in ("fetch", "irq")},
                       from_end_echo={event: difference(bounds, control["from_end_echo"][event])
                                      for event, bounds in current["from_end_echo"].items()
                                      if event in control["from_end_echo"]})


def check(p):
    if p["flags"] or p["complete"] != p["total"] or any(r["flags"] for r in p["rows"]):
        raise ValueError(f"RFO1 guest flags {p['flags']:#x} and {p['complete']}/{p['total']} visits")
    if (p["base"], p["code"], p["plan"], p["cpu_write"], p["cpu_lw"], p["vi"], p["rsp_pcs"]) != (
            0x1A30C0, 0x801A6000, 0x801A6400, 0x801A60A4, 0x801A60E4, [0, 0, 0x03FF0000],
            [0x534, 0x538, 0x53C, 0x594]):
        raise ValueError("RFO1 sampled layout or VI state")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    groups = observations(report)
    report["edges"] = list(groups.values())
    report["contrasts"] = list(comparisons(groups))
    print(json.dumps(report, indent=2))
    if args.check:
        check(report)


if __name__ == "__main__":
    main()
