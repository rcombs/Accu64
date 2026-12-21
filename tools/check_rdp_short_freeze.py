#!/usr/bin/env python3
"""Decode the reciprocal TFR1 LoadBlock freeze and thaw observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_short_tmem import COUNTER_MASK, HEADER, difference, edge, read, relative, state

ROW = Struct(">82I")
MODES = ("early-sham", "early-freeze", "active-sham", "active-freeze")
OBSERVERS = ("pre-status", "pre-tmem", "early-hold-status", "early-hold-tmem",
             "late-hold-status", "late-hold-tmem", "late-hold-current", "post-status", "post-tmem", "irq")
FOCUS = ("focus-status", "focus-tmem", "focus-irq")
DEVICES = ("sp_status", "ai_len", "ai_status", "pi_status", "si_status", "ri")
VISITS = 2
ARMS = (len(MODES) * 2 - 1) * len(OBSERVERS)
RECIPROCAL = VISITS * ARMS
BASE, CODE, PLAN = 0x1A30C0, 0x801A6000, 0x801A6400
MI_DP = 0x20
FROZEN, TMEM_BUSY = 0x02, 0x10


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated TFR1 header")
    (magic, size, total, complete, flags, base, end, code, plan, frame, seed,
     control, h_start, v_start) = HEADER.unpack_from(raw)
    if ((magic, size, total, base, end, code, plan, frame, seed) !=
            (0x54465231, ROW.size, RECIPROCAL + 2, BASE, BASE + 24, CODE, PLAN, 0x1A3300, 0x1A3780)
            or complete > total or len(raw) != HEADER.size + total * size):
        raise ValueError("Unexpected TFR1 layout")
    rows = []
    focus = None
    for index in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + index * size)
        visit, mode, load, obs, row_flags = w[:5]
        if index < RECIPROCAL:
            v, slot = divmod(index, ARMS)
            if v:
                slot = ARMS - 1 - slot
            if (visit, mode, load, obs) != (v, slot // 20, slot // 10 % 2, slot % 10):
                raise ValueError(f"Unexpected TFR1 row order at {index}")
        else:
            if index == RECIPROCAL and obs in range(len(OBSERVERS), len(OBSERVERS) + len(FOCUS)):
                focus = obs
            if (visit, mode, load, obs) != (VISITS, 2 + index - RECIPROCAL, 1, focus):
                raise ValueError(f"Unexpected TFR1 focus at {index}")
        offered_end, set_age, thaw_age, sample_age, set_word, clear_word = w[5:11]
        offer = list(w[14:16])
        clock = read(w[11:14], offer)
        freeze, thaw = list(w[16:18]), list(w[18:20])
        tap = read(w[20:23], offer)
        irq = edge(w[23:29], offer)
        extra_age = w[29]
        extra = read(w[30:33], offer)
        before, after, late = (state(w[n:n + 7], offer) for n in (33, 40, 47))
        device_states = [dict(zip(DEVICES, w[n:n + 6], strict=True)) for n in (54, 60)]
        ack_count = list(w[66:68])
        ack, start, final_end, before_beam, after_beam, source, image, block, block_data, pixels, bp, bg, bs, stalled = w[68:]
        listing = (OBSERVERS + FOCUS)[obs]
        expected_age = (set_age - 32, set_age - 32, 176, 176, 336, 336, 336, 528, 496, 400, 336, 336, 400)[obs]
        allowed_ages = (496, expected_age) if listing == "post-status" else (expected_age,)
        if ((offered_end, set_age, thaw_age, set_word, clear_word)
                != (end, 136 if mode & 2 else 48, 432, 8 if mode & 1 else 0, 4 if mode & 1 else 0)
                or sample_age not in allowed_ages) and not row_flags:
            raise ValueError(f"Unexpected TFR1 schedule at {index}")
        for sample in (tap, extra):
            if sample and listing.endswith("tmem"):
                sample["increment"] = (sample["value"] - before["tmem"]) & COUNTER_MASK
            if sample and listing.endswith("status"):
                sample["frozen"] = bool(sample["value"] & FROZEN)
                sample["busy"] = bool(sample["value"] & TMEM_BUSY)
        thaw_aperture = relative(thaw, offer)
        irq_last_clear = irq["before"]["age"] if irq["before"] else None
        rows.append(dict(index=index, visit=visit, mode=MODES[mode], load=bool(load), observer=listing,
                         flags=row_flags, planned=[set_age, thaw_age, sample_age, extra_age], commands=[set_word, clear_word],
                         offer=offer, freeze_count=freeze, thaw_count=thaw, freeze_age=relative(freeze, offer),
                         thaw_age=thaw_aperture, launch=relative(offer, clock["count"]) if clock else None,
                         clock=clock, sample=tap, extra=extra, irq=irq, irq_from_thaw=difference(irq["bound"], thaw_aperture),
                         irq_last_clear_from_thaw=difference(irq_last_clear, thaw_aperture),
                         before=before, after=after, late=late if obs >= len(OBSERVERS) else None, stalled=bool(stalled),
                         ack=ack, ack_count=ack_count, start=start, end=final_end,
                         beam=[before_beam, after_beam], devices_before=device_states[0], devices_after=device_states[1],
                         source=source, image=image, block=[block, block_data], pixels_hash=pixels,
                         bad_pixels=bp, bad_guards=bg, bad_source=bs,
                         final_tmem=(after["tmem"] - before["tmem"]) & COUNTER_MASK))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, total=total, flags=flags, rows=rows,
                vi=[control, h_start, v_start], base=base, end=end, code=code, plan=plan, frame=frame, seed=seed)


def intersection(a, b):
    if a is None or b is None:
        return None
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def contrasts(report):
    table = {(r["visit"], r["mode"], r["load"], r["observer"]): r for r in report["rows"]}
    for r in report["rows"]:
        if not r["mode"].endswith("-freeze"):
            continue
        sham = table.get((r["visit"], r["mode"].replace("-freeze", "-sham"), r["load"], r["observer"]))
        if sham is None or r["sample"] is None or sham["sample"] is None:
            continue
        launch, freeze, thaw = (intersection(r[k], sham[k]) for k in ("launch", "freeze_age", "thaw_age"))
        issue = intersection(r["sample"]["issue"], sham["sample"]["issue"])
        read_window = intersection(r["sample"]["age"], sham["sample"]["age"])
        sample = read_window if r["observer"] in ("focus-status", "focus-irq") else issue
        matched = all(w is not None for w in (launch, freeze, thaw, sample)) and r["beam"] == sham["beam"]
        row = dict(visit=r["visit"], mode=r["mode"], load=r["load"], observer=r["observer"], matched=matched,
                   launch=launch, freeze=freeze, thaw=thaw, sample=sample, issue=issue, read_window=read_window,
                   frozen_value=r["sample"]["value"], sham_value=sham["sample"]["value"])
        if r["observer"].endswith("tmem"):
            row.update(frozen_ticks=r["sample"]["increment"], sham_ticks=sham["sample"]["increment"])
            row["signed_ticks"] = row["frozen_ticks"] - row["sham_ticks"] if matched else None
        if r["extra"] and sham["extra"]:
            row["extra_issue"] = intersection(r["extra"]["issue"], sham["extra"]["issue"])
            row["extra_read_window"] = intersection(r["extra"]["age"], sham["extra"]["age"])
            if r["observer"].endswith("tmem"):
                row["frozen_held_gain"] = r["sample"]["increment"] - r["extra"]["increment"]
                row["sham_held_gain"] = sham["sample"]["increment"] - sham["extra"]["increment"]
        if r["observer"].endswith("irq"):
            row["signed_irq"] = difference(r["irq"]["bound"], sham["irq"]["bound"]) if matched else None
            row["frozen_from_thaw"] = r["irq_from_thaw"]
            row["sham_from_thaw"] = sham["irq_from_thaw"]
        yield row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["contrasts"] = list(contrasts(report))
    print(json.dumps(report, indent=2))
    return bool(args.check and (report["flags"] or report["complete"] != report["total"]
                                or any(r["flags"] for r in report["rows"])
                                or report["vi"] != [0, 0, 0x03FF0000]))


if __name__ == "__main__":
    raise SystemExit(main())
