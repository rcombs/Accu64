#!/usr/bin/env python3
"""Decode short mapped FullSync cursor, raw MI.DP, and ACK visits."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_short_tmem import COUNTER_MASK, HEADER, delta, difference, edge, read, relative, state

ROW = Struct(">65I")
LISTS = ("bare", "nop-prefix", "loadsync-prefix", "pipesync-prefix", "nop-only")
OBSERVERS = ("current", "irq")
DEVICES = ("sp_status", "ai_len", "ai_status", "pi_status", "si_status", "ri")
VISITS = 4
PER_VISIT = len(LISTS) * len(OBSERVERS)
BASE, CODE, PLAN = 0x1A30C0, 0x801A6000, 0x801A6400
LIMIT, SETTLE = 1024, 1536
MI_DP = 0x20


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SFR1 header")
    (magic, stride, total, complete, flags, base, code, plan, vi_control, h_start, v_start,
     limit, settle, visits) = HEADER.unpack_from(raw)
    if ((magic, stride, total, visits, base, code, plan, limit, settle) !=
            (0x53465231, ROW.size, VISITS * PER_VISIT, VISITS, BASE, CODE, PLAN, LIMIT, SETTLE)
            or len(raw) != HEADER.size + total * stride or complete > total):
        raise ValueError("Unexpected SFR1 layout")
    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, listing, observer, errors = w[:4]
        v, slot = divmod(i, PER_VISIT)
        if v & 1:
            slot = PER_VISIT - 1 - slot
        if (visit, listing, observer) != (v, *divmod(slot, len(OBSERVERS))):
            raise ValueError(f"Unexpected SFR1 arm at row {i}")
        end, age, kind = w[4:7]
        if (end, age, kind) != (base + (8 if listing == 0 else 24), 0, 1):
            raise ValueError(f"Unexpected SFR1 plan at row {i}")
        offer = list(w[7:9])
        sampled, unexpected = (edge(w[n:n + 6], offer) for n in (9, 15))
        clock = read(w[21:24], offer)
        before, after = (state(w[n:n + 7], offer) for n in (24, 31))
        ack_time = list(w[38:40])
        ack, start, final_end, beam_before, beam_after = w[40:45]
        devices = [dict(zip(DEVICES, w[n:n + 6], strict=True)) for n in (45, 51)]
        rows.append(dict(index=i, visit=visit, list=LISTS[listing], observer=OBSERVERS[observer], flags=errors,
                         offer=offer, launch=relative(offer, clock["count"]) if clock else None,
                         edge=sampled, unused_edge=unexpected, idle_clock=clock, before=before, after=after,
                         ack=ack, ack_count=ack_time, ack_age=relative(ack_time, offer),
                         start=start, end=final_end, offered_end=end, beam=[beam_before, beam_after],
                         devices_before=devices[0], devices_after=devices[1], words=list(w[57:65]),
                         tmem_ticks=(after["tmem"] - before["tmem"]) & COUNTER_MASK))
    return dict(sha256=sha256(raw).hexdigest(), flags=flags, complete=complete, total=total, rows=rows,
                base=base, code=code, plan=plan, vi=[vi_control, h_start, v_start])


def quiet(devices):
    return (devices["sp_status"] & 0xD == 1 and not devices["ai_len"] and not devices["ai_status"] & 0xC0000000
            and not (devices["pi_status"] | devices["si_status"]) & 3 and bool(devices["ri"] & 0x20000))


def functional(p):
    issues = []
    if p["complete"] != p["total"] or p["vi"] != [0, 0, 0x03FF0000]:
        issues.append(("incomplete or VI running", p["complete"]))
    for r in p["rows"]:
        i, listing = r["index"], r["list"]
        offer = r["offer"]
        before, after = r["before"], r["after"]
        sampled = r["edge"]
        assert r["observer"] in OBSERVERS
        through_irq = r["observer"] == "irq"
        raises = listing != "nop-only"
        prefix = {"bare": 0xE9000000, "loadsync-prefix": 0xE6000000, "pipesync-prefix": 0xE7000000}
        command = [prefix.get(listing, 0), 0, 0, 0, 0xE9000000 if raises and listing != "bare" else 0,
                   0, 0, 0x735AC36D]
        if r["words"] != command or r["start"] != p["base"] or r["end"] != r["offered_end"]:
            issues.append(("command or guard", i))
        if (not quiet(r["devices_before"]) or not quiet(r["devices_after"]) or r["beam"][0] != r["beam"][1]
                or (before["mi"] | r["ack"]) & MI_DP or bool(after["mi"] & MI_DP) != raises
                or (before["status"] | after["status"]) & 0x752 or r["tmem_ticks"]
                or before["current"] == r["end"] or after["current"] != r["end"]):
            issues.append(("idle state, guard or ACK", i))
        clock = r["idle_clock"]
        if (clock is None or not 0 <= delta(offer[1], offer[0]) <= 64
                or not 0 <= delta(offer[0], clock["count"][1]) <= 32
                or not 0 <= delta(clock["count"][1], clock["count"][0]) <= 128
                or delta(offer[0], before["count"][1]) < 0 or delta(after["count"][0], offer[0]) < SETTLE
                or delta(r["ack_count"][0], after["count"][1]) < 0
                or not 0 <= delta(r["ack_count"][1], r["ack_count"][0]) <= 128):
            issues.append(("launch, settle or ACK aperture", i))
        a, b = sampled["before"], sampled["after"]
        if through_irq and not raises:
            if b or not a or a["value"] & MI_DP or delta(a["count"][1], offer[0]) < LIMIT:
                issues.append(("NoOp IRQ freshness", i))
        else:
            mask = MI_DP if through_irq else 0xFFFFFFFF
            expected = MI_DP if through_irq else r["end"]
            if (not b or b["value"] & mask != expected or (a and a["value"] & mask == expected)
                    or not 0 < delta(b["count"][1], offer[0]) < LIMIT
                    or not 0 <= delta(b["count"][1], b["count"][0]) <= 128):
                issues.append(("sampled edge", i))
        if r["unused_edge"]["after"] or r["unused_edge"]["before"]:
            issues.append(("observer isolation", i))
    return issues


def common_launch(*rows):
    if not all(row["launch"] for row in rows) or len({tuple(row["beam"]) for row in rows}) != 1:
        return None
    lo = max(row["launch"][0] for row in rows)
    hi = min(row["launch"][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def paired(report):
    index = {(r["visit"], r["list"], r["observer"]): r for r in report["rows"]}
    if len(index) != report["total"]:
        return
    for visit in range(VISITS):
        for observer in OBSERVERS:
            for earlier, later in (("bare", "nop-prefix"), ("nop-prefix", "loadsync-prefix"),
                                   ("nop-prefix", "pipesync-prefix"), ("loadsync-prefix", "pipesync-prefix")):
                a, b = (index[visit, name, observer] for name in (earlier, later))
                launch = common_launch(a, b)
                yield dict(visit=visit, event=observer, earlier=earlier, later=later, launch=launch,
                           counts=difference(b["edge"]["bound"], a["edge"]["bound"]) if launch else None)
        for listing in LISTS[:-1]:
            a, b = (index[visit, listing, obs] for obs in OBSERVERS)
            launch = common_launch(a, b)
            yield dict(visit=visit, event="irq-minus-current", list=listing, launch=launch,
                       counts=difference(b["edge"]["bound"], a["edge"]["bound"]) if launch else None)


def comparison(p, ref):
    for row, old in zip(p["rows"], ref["rows"], strict=False):
        launch = common_launch(row, old)
        yield dict(index=row["index"], list=row["list"], observer=row["observer"], launch=launch,
                   bounds=row["edge"]["bound"], reference_bounds=old["edge"]["bound"],
                   counts=difference(row["edge"]["bound"], old["edge"]["bound"]) if launch else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["functional_errors"] = functional(p)
    p["contrasts"] = list(paired(p))
    if args.reference:
        p["comparison"] = list(comparison(p, decode(args.reference.read_bytes())))
    print(json.dumps(p, indent=2))
    return bool(args.check and (p["flags"] or p["functional_errors"]
                                or any(not row["launch"] for row in p["contrasts"])))


if __name__ == "__main__":
    raise SystemExit(main())
