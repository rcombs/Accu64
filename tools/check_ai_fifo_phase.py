#!/usr/bin/env python3
"""Decode bracketed AI FIFO offers, promotion IRQs and VI samples."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">43I")
TRIAL = struct.Struct(">199I")
ANCHORED = struct.Struct(">203I")
VISITS = 2
ORDERS = ("forward", "reverse")
MODES = ("early", "late")
RETRACES = 5
LENGTHS = (2112, 2176, 2240)
FIFO, BUSY, FULL = 0xc0000000, 0x40000000, 0x80000000
MI_AI, MI_VI = 4, 8
PHASE_GAP, SECOND_GAP, REPLENISH_DELAY = 65536, 4096, 180224
TRIALS = VISITS * len(ORDERS) * len(MODES)
VI_NAMES = ("control", "origin", "width", "intr", "current", "burst", "v_sync",
            "h_sync", "leap", "h_start", "v_start", "v_burst", "x_scale", "y_scale")


def relative(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def order_of(interval):
    if interval[1] < 0:
        return "before"
    if interval[0] > 0:
        return "after"
    return "overlap"


def sample(words):
    lo, hi, status, length, confirmed, beam, mi = words
    fifo = status & FIFO
    return dict(count=[lo, hi], status=status, length=length, confirmed=confirmed, beam=beam, mi=mi,
                busy=bool(fifo & BUSY), full=bool(fifo & FULL), stable=fifo == confirmed & FIFO)


def offer(words):
    return dict(count=list(words[:2]), due=words[2], address=words[3], length=words[4],
                before=sample(words[5:12]), after=sample(words[12:19]))


def interrupt(words):
    return dict(edge=list(words[:2]), prior=sample(words[2:9]), service=sample(words[9:16]),
                ack=list(words[16:18]), mi_after=words[18])


def retrace(words):
    return dict(edge=list(words[:2]), sample=sample(words[2:9]), ack=list(words[9:11]), mi_after=words[11])


def opening_length(offered, irqs):
    if not offered:
        return None

    first = offered[0]

    def aperture(state, descriptor, irq):
        return dict(state, descriptor_bytes=descriptor["length"],
                    length_minus_descriptor_bytes=state["length"] - descriptor["length"],
                    read_span_count=state["count"][1] - state["count"][0],
                    from_len_write=relative(state["count"], descriptor["count"]),
                    from_first_len_write=relative(state["count"], first["count"]),
                    from_raw_edge=relative(state["count"], irq["edge"]) if irq else None)

    admission = irqs[0] if irqs else None
    post = aperture(first["after"], first, admission)
    service = aperture(admission["service"], first, admission) if admission else None
    promotion = irqs[1] if len(irqs) > 1 and len(offered) > 1 else None
    return dict(first_post_write=post, first_irq_service=service,
                first_promotion_service=aperture(promotion["service"], offered[1], promotion) if promotion else None,
                post_write_minus_first_service_bytes=post["length"] - service["length"] if service else None,
                first_service_from_post_write=relative(service["count"], post["count"]) if service else None,
                first_len_write_to_raw_promotion=promotion["from_first_len_write"] if promotion else None)


def read_trial(words):
    offered = [offer(words[i:i + 19]) for i in (25, 44, 63)]
    irqs = [interrupt(words[i:i + 19]) for i in (82, 101, 120)]
    fields = [retrace(words[i:i + 12]) for i in range(139, 199, 12)]
    for i, entry in enumerate(offered[:words[1]]):
        ref = fields[1 if i == 2 else 0]["edge"]
        entry["from_retrace"] = relative(entry["count"], ref) if ref[1] else None
    for i, event in enumerate(irqs[:words[2]]):
        event["from_len_write"] = relative(event["edge"], offered[i]["count"])
        event["from_first_len_write"] = relative(event["edge"], offered[0]["count"])
        event["observed_edges_apart"] = relative(event["edge"], irqs[i - 1]["edge"]) if i else None
    for i, field in enumerate(fields[:words[3]]):
        aperture = field["sample"]["count"]
        field["ai_relative_to_sample"] = [
            {kind: relative(b, aperture) for kind, b in
             (("raw_edge", e["edge"]), ("service", e["service"]["count"]), ("ack", e["ack"]))}
             for e in irqs[:words[2]]
        ]
        field["ai_ack_order"] = [order_of(e["ack"]) for e in field["ai_relative_to_sample"]]
        field["period"] = relative(field["edge"], fields[i - 1]["edge"]) if i else None
    refill = None
    if len(words) == 203:
        refill = dict(edge=list(words[199:201]), prior=words[201], next=words[202],
                      to_promotion=relative(irqs[1]["edge"], words[199:201]) if words[2] >= 2 else None)
    return dict(refill=refill, failed=words[0], offered=words[1], irq_count=words[2], retrace_count=words[3],
                epoch=words[4], anchor=[list(words[5:7]), list(words[7:9])], field_estimate=words[9],
                devices_before=list(words[10:14]), devices_after=list(words[14:18]),
                drain=sample(words[18:25]), offers=offered, ai_irqs=irqs, retraces=fields,
                opening_length=opening_length(offered[:words[1]], irqs[:words[2]]))


def comparison(early, late):
    return dict(offers_from_retrace=[
                    relative(l["from_retrace"], e["from_retrace"])
                    if l.get("from_retrace") and e.get("from_retrace") else None
                    for e, l in zip(early["offers"], late["offers"], strict=True)],
                offers_from_deadline=[
                    relative(relative(l["count"], [l["due"]] * 2),
                             relative(e["count"], [e["due"]] * 2))
                    for e, l in zip(early["offers"], late["offers"], strict=True)],
                retraces=[dict(length=l["sample"]["length"] - e["sample"]["length"],
                               from_anchor=relative(l["edge"], e["edge"]),
                               irq_from_sample={kind: relative(l["ai_relative_to_sample"][i][kind],
                                                                 e["ai_relative_to_sample"][i][kind])
                                                for kind in ("raw_edge", "service", "ack")}
                               if i < min(early["irq_count"], late["irq_count"],
                                          early["retrace_count"], late["retrace_count"]) else None)
                          for i, (e, l) in enumerate(zip(early["retraces"], late["retraces"], strict=True))])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated FIFO header")
    h = HEADER.unpack_from(raw)
    if h[1] not in (1, 2) or (h[0], h[2]) != (0x41465031, 1) or h[7:11] != (1520, 22, PHASE_GAP, REPLENISH_DELAY):
        raise ValueError("Invalid AI FIFO phase header")
    layout = TRIAL if h[1] == 1 else ANCHORED
    if len(raw) != HEADER.size + TRIALS * layout.size:
        raise ValueError("Incorrect FIFO packet size")
    rows = iter(layout.iter_unpack(raw[HEADER.size:]))
    visits = []
    for _ in range(VISITS):
        arms = {}
        for order in ORDERS:
            pair = {mode: read_trial(next(rows)) for mode in MODES}
            pair["late_minus_early"] = comparison(pair["early"], pair["late"])
            arms[order] = pair
        visits.append(arms)
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], dacrate=h[7], precision=h[8],
                phase_gap=h[9], replenish_delay=h[10], guard_errors=h[11],
                inherited=sample(h[12:19]), final=sample(h[19:26]),
                vi=dict(zip(VI_NAMES, h[26:40], strict=True)), sources=list(h[40:43]), visits=visits)


def is_idle(s):
    return s["stable"] and not s["busy"] and not s["full"] and not s["length"] and not s["mi"] & MI_AI


def quiet(words):
    sp, dp, pi, si = words
    return sp & 0xd == 1 and not dp & 0x742 and not (pi | si) & 3


def functional(data):
    problems = []
    if (data["failed"], data["tv"], data["attempted"], data["complete"], data["guard_errors"]) != (
            0, 1, 8, 8, 0) or not is_idle(data["final"]):
        problems.append(f"setup/drain {data['failed']:#x}, {data['complete']}/8 complete")
    vi = data["vi"]
    if (vi["control"], vi["intr"], vi["width"], vi["h_start"], vi["v_start"], vi["h_sync"],
            vi["v_sync"], vi["leap"]) != (0x13016, 2, 320, 0, 0x03ff0000, 3093, 525, 0x0c150c15):
        problems.append("VI geometry")
    sources = data["sources"]
    if any(not address or address & 0x1fff for address in sources) or len(set(sources)) != 3:
        problems.append("PCM alignment")
    for n, visit in enumerate(data["visits"], 1):
        for order, pairs in visit.items():
            lengths = LENGTHS if order == "forward" else LENGTHS[::-1]
            addresses = sources if order == "forward" else sources[::-1]
            for mode in MODES:
                row = pairs[mode]
                label = f"visit {n} {order} {mode}"
                if row["failed"] or (row["offered"], row["irq_count"], row["retrace_count"]) != (3, 3, 5):
                    problems.append(f"{label} partial trial {row['failed']:#x}")
                    continue
                if not quiet(row["devices_before"]) or not quiet(row["devices_after"]):
                    problems.append(f"{label} other devices active")
                if (not is_idle(row["drain"]) or not row["drain"]["count"][1]
                        or not is_idle(row["retraces"][-1]["sample"])):
                    problems.append(f"{label} drain")
                first = row["field_estimate"] + (PHASE_GAP if mode == "late" else -PHASE_GAP)
                due = (first, first + SECOND_GAP, row["retraces"][1]["edge"][1] + REPLENISH_DELAY)
                for i, (write, address, length, target) in enumerate(zip(
                        row["offers"], addresses, lengths, due, strict=True)):
                    s = write["after"]
                    if (write["length"], write["address"], write["due"]) != (length, address, target) or not (
                            target <= write["count"][0] <= write["count"][1] <= target + 1024):
                        problems.append(f"{label} offer {i + 1} timing or data")
                    if not s["stable"] or not s["busy"] or s["full"] != bool(i) or not s["length"]:
                        problems.append(f"{label} offer {i + 1} did not enter the FIFO")
                if refill := row["refill"]:
                    target = lengths[0] - 40
                    lo, hi = refill["edge"]
                    if ((refill["prior"], refill["next"]) != (target + 8, target)
                            or not row["offers"][1]["count"][1] <= lo <= hi < row["offers"][0]["count"][1] + 14000):
                        problems.append(f"{label} fifth LEN decrement")
                sign = "before" if mode == "early" else "after"
                if any(order_of(w["from_retrace"]) != sign for w in row["offers"][:2]):
                    problems.append(f"{label} missed submission phase")
                for event in row["ai_irqs"]:
                    if not event["service"]["mi"] & MI_AI or event["mi_after"] & MI_AI:
                        problems.append(f"{label} raw AI or ACK")
                for field in row["retraces"]:
                    s = field["sample"]
                    if (s["beam"] & 0x3fe != 2 or not s["mi"] & MI_VI or field["mi_after"] & MI_VI
                            or s["length"] & 7 or s["length"] > LENGTHS[-1]
                            or field["period"] and not 760000 <= field["period"][0] <= field["period"][1] <= 805000):
                        problems.append(f"{label} VI edge or readback")
    return problems



def phase_problems(data):
    problems = []
    for n, visit in enumerate(data["visits"], 1):
        for order, pair in visit.items():
            first_band = (765000, 770000) if order == "forward" else (812000, 816500)
            for mode in MODES:
                row = pair[mode]
                label = f"visit {n} {order} {mode}"
                flags = ((FIFO, BUSY, BUSY, 0, 0) if mode == "early" else (0, FIFO, FIFO, BUSY, 0))
                for i, (field, expected) in enumerate(zip(row["retraces"], flags, strict=True)):
                    s = field["sample"]
                    if not s["stable"] or s["status"] & FIFO != expected or bool(s["length"]) != bool(expected):
                        problems.append(f"{label} retrace {i} FIFO state")
                    if i < 3:
                        sign = "before" if mode == "early" else "after"
                        if any(order_of(interval) != sign
                               for interval in field["ai_relative_to_sample"][i].values()):
                            problems.append(f"{label} retrace {i} IRQ, service or ACK order")
                if refill := row["refill"]:
                    expected = refill["next"] // 8 * 2931
                    lo, hi = refill["to_promotion"]
                    if not expected - 128 <= lo <= hi <= expected + 128:
                        problems.append(f"{label} remaining playback {lo} to {hi}")
                    lo, hi = row["ai_irqs"][2]["observed_edges_apart"]
                    if not 797100 <= lo <= hi <= 797380:
                        problems.append(f"{label} second promotion {lo} to {hi}")
                    for field in row["retraces"][1:]:
                        lo, hi = field["period"]
                        if not 783300 <= lo <= hi <= 783775:
                            problems.append(f"{label} retrace {lo} to {hi}")
                lo, hi = row["ai_irqs"][1]["observed_edges_apart"]
                if not first_band[0] <= lo <= hi <= first_band[1]:
                    problems.append(f"{label} admission-to-first-promotion bracket {lo} to {hi}")
    return problems


def span(values):
    values = list(values)
    return [min(values), max(values)]


def bounds(brackets):
    brackets = list(brackets)
    return [min(lo for lo, _ in brackets), max(hi for _, hi in brackets)]


def summarize(data):
    problems = functional(data)
    arms = {}
    for order in ORDERS:
        pairs = [visit[order] for visit in data["visits"]]
        row = {}
        for mode in MODES:
            records = [p[mode] for p in pairs]
            if any(r["retrace_count"] != RETRACES or r["offered"] != 3 or r["irq_count"] != 3 for r in records):
                continue
            row[mode] = dict(
                len_write_from_retrace=[bounds(r["offers"][i]["from_retrace"] for r in records) for i in range(3)],
                opening_length=[r["opening_length"] for r in records],
                ai_edge_intervals=[bounds(r["ai_irqs"][i]["observed_edges_apart"] for r in records)
                                   for i in range(1, 3)],
                prior_len=[span(r["ai_irqs"][i]["prior"]["length"] for r in records) for i in range(3)],
                service_len=[span(r["ai_irqs"][i]["service"]["length"] for r in records) for i in range(3)],
                retraces=[dict(length=span(s["sample"]["length"] for s in fields),
                               fifo=sorted({s["sample"]["status"] & FIFO for s in fields}),
                               ack_orders=[s["ai_ack_order"] for s in fields])
                          for i in range(RETRACES) for fields in ([r["retraces"][i] for r in records],)],
                same_field_irq=[{kind: bounds(r["retraces"][i]["ai_relative_to_sample"][i][kind]
                                              for r in records) for kind in ("raw_edge", "service", "ack")}
                                for i in range(3)],
                drain_from_retrace_3=bounds(relative(r["drain"]["count"], r["retraces"][3]["sample"]["count"])
                                             for r in records))
        if all(mode in row for mode in MODES):
            row["late_minus_early_offers"] = [
                bounds(p["late_minus_early"]["offers_from_retrace"][i] for p in pairs) for i in range(3)]
            row["late_minus_early"] = [
                dict(length=span(p["late_minus_early"]["retraces"][i]["length"] for p in pairs),
                     irq_from_sample={kind: bounds(p["late_minus_early"]["retraces"][i]["irq_from_sample"][kind]
                                                   for p in pairs) for kind in ("raw_edge", "service", "ack")}
                     if i < 3 else None)
                for i in range(RETRACES)]
        arms[order] = row
    return dict(failed=data["failed"], complete=data["complete"], issues=problems,
                phase_issues=phase_problems(data) if not problems else None, orders=arms)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="pool paired observations")
    parser.add_argument("--check", action="store_true", help="verify the queue, phase coverage, guards and ACK")
    parser.add_argument("--check-phase", action="store_true", help="verify the console-qualified transient")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_phase:
            problems = functional(data)
            if args.check_phase and not problems:
                problems = phase_problems(data)
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
