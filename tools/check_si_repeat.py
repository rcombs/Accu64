#!/usr/bin/env python3
"""Decode fixed-layout SST3 result-copy and elapsed-matched SI repeats."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">53I")
ROW = Struct(">69I")
WORK = ("dependent", "independent", "register_sham")
SI_BUSY, SI_IRQ, MI_SI = 3, 0x1000, 2


def elapsed(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def window(later, earlier):
    return [elapsed(later[0], earlier[1]), elapsed(later[1], earlier[0])]


def difference(x, y):
    return [x[0] - y[1], x[1] - y[0]] if x is not None and y is not None else None


def overlap(x, y):
    lo, hi = max(x[0], y[0]), min(x[1], y[1])
    return [lo, hi] if lo <= hi else None


def compare(a, b):
    clocks = ("reoffer_from_observed_idle", "reoffer_from_completion", "previous_busy_service",
              "next_service", "load", "store", "load_span", "store_span", "offer_to_offer")
    return dict(common_reoffer=overlap(a["reoffer_from_observed_idle"], b["reoffer_from_observed_idle"]),
                common_completion_age=overlap(a["reoffer_from_completion"], b["reoffer_from_completion"]),
                signed={key: difference(a[key], b[key]) for key in clocks})


def controls(rows):
    complete = [r for r in rows if r["sequence"] and r["complete"] == 1]
    comparisons = []
    for a in complete:
        if a["work"] != "dependent":
            continue
        for b in complete:
            signature = ("visit", "mask", "nominal", "tap")
            if a is b or any(a[k] != b[k] for k in signature):
                continue
            axes = [k for k in ("work", "delay", "row", "alias") if a[k] != b[k]]
            if len(axes) == 1 and (axes[0] != "delay" or not a["delay"]):
                candidate, control = (b, a) if axes[0] == "delay" else (a, b)
                comparisons.append(dict(axis=axes[0], candidate=candidate["key"], control=control["key"],
                                        **compare(candidate, control)))
    return comparisons


def valid_tag(tag, address):
    return tag & 0xc0 == 0x80 and tag & 0x0fffff00 == (address & 0x1ffff000) >> 4


def decode(raw):
    if len(raw) < HEADER.size or (len(raw) - HEADER.size) % (2 * ROW.size):
        raise ValueError("Unexpected SST3 packet length")
    h = HEADER.unpack_from(raw)
    if h[0] != 0x53535433 or h[1] != ROW.size or h[2] != (len(raw) - HEADER.size) // ROW.size:
        raise ValueError("Unexpected SST3 header")
    per_visit = h[2] // 2
    buffer, same, other, code, issuer, issue, poll, load_pc, store_pc, size = h[7:17]
    errors, rows = [], []
    if (buffer ^ same) & ~0x7ff or (same ^ other) != 0x800 or code & 31 or issuer & 31:
        errors.append("Physical row or issuer alignment")
    if h[5:7] != (15, 0) or h[17] & 1 or h[18] & MI_SI or h[19] or h[20]:
        errors.append("Controller fixture, IRQ masks or quiet video/audio")
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, key = divmod(i, per_visit)
        source, target, value, dispatch, delay, tap, entry, loops = w[:8]
        prior, idle = w[8:10], w[10:12]
        busy, prior_status = w[12:14]
        load, store, offer, edge = w[14:16], w[16:18], w[18:20], w[20:22]
        negative, observed, copied, complete, code_tag, poll_tag = w[22:28]
        seq, flags, mask, nominal, work, row, alias, upload, stored, untouched = w[28:38]
        before, after, ack, reply = w[38:43], w[43:48], w[48:53], w[53:]
        if seq and complete:
            expected_seq = i + 1 if not visit else 2 * per_visit - key
            if seq != expected_seq or source != buffer | 0xa0000000 or mask not in (0, 15):
                errors.append(f"{visit}/{key}: order, destination or reply mask")
            if target != (other if row else same) | 0xa0000000 or entry != issuer | (alias << 29):
                errors.append(f"{visit}/{key}: store or issuer address")
            if (before[3] & (SI_BUSY | SI_IRQ) or before[4] & MI_SI or
                after[2] != buffer + 56 or after[3] & (SI_BUSY | SI_IRQ) != SI_IRQ or
                not after[4] & MI_SI or ack[3] & (SI_BUSY | SI_IRQ) or ack[4] & MI_SI):
                errors.append(f"{visit}/{key}: SI ownership or IRQ ACK")
            if not valid_tag(code_tag, issuer) or not valid_tag(poll_tag, poll):
                errors.append(f"{visit}/{key}: warmed I-cache tags")
            expected_value = 0 if mask else 0xffffffff
            expected_store = 0xb7532da6 if work == 2 else expected_value ^ 2
            if copied != expected_value or stored != expected_store or untouched or reply[7] != expected_value:
                errors.append(f"{visit}/{key}: copied value, store guard or reply")
        actual = complete == 1
        rows.append(dict(key=(visit, key), visit=visit, sequence=seq, flags=flags, mask=mask, nominal=nominal,
                         work=WORK[work], row=row, alias=alias, tap=tap, dispatch=dispatch, delay=delay,
                         source=source, destination=target, entry=entry, iterations=loops,
                         upload_done=upload, stored=stored, untouched=untouched, copied=copied,
                         complete=complete, reply=reply, before=before, after=after, ack=ack,
                         previous_offer=prior, previous_busy=busy, previous_idle=idle, previous_status=prior_status,
                         load_stamps=load, store_stamps=store, next_offer=offer,
                         next_negative=negative, next_edge=edge, observed=observed, tags=(code_tag, poll_tag),
                         reoffer_from_observed_idle=window(offer, idle) if actual else None,
                         reoffer_from_completion=window(offer, (busy, idle[1])) if actual else None,
                         previous_busy_service=window((busy, idle[1]), prior) if actual else None,
                         next_service=window((negative, edge[1]), offer) if actual else None,
                         offer_to_offer=window(offer, prior) if actual else None,
                         load=window(load, idle) if actual else None, store=window(store, idle) if actual else None,
                         load_span=[elapsed(load[1], load[0])] * 2 if actual else None,
                         store_span=[elapsed(store[1], store[0])] * 2 if actual else None))
    return dict(sha256=sha256(raw).hexdigest(), completed=h[3], trials=h[2], failed=h[4],
                addresses=dict(buffer=buffer, same=same, other=other, code=code, issuer=issuer, issue=issue,
                               poll=poll, load=load_pc, store=store_pc, image_bytes=size),
                uploads=(h[21:37], h[37:53]), errors=errors, rows=rows, comparisons=controls(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="require complete and passing guest checks")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    references = {}
    for path in args.reference:
        ref = decode(path.read_bytes())
        references[ref["sha256"]] = [dict(key=a["key"], **compare(a, b))
                                     for a, b in zip(result["rows"], ref["rows"], strict=True)
                                     if a["complete"] == b["complete"] == 1]
    result["references"] = references
    print(json.dumps(result, indent=2))
    return bool(args.check and (result["failed"] or result["errors"] or result["completed"] != result["trials"]))


if __name__ == "__main__":
    raise SystemExit(main())
