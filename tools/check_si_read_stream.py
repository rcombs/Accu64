#!/usr/bin/env python3
"""Decode #551 SST1 repeated SI read timing and reply witnesses."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">20I")
ROW = struct.Struct(">158I")
MODES = ("sticky", "ack", "quiet")
STATUS_NAMES = ("before", "first", "busy", "irq", "idle", "after_ack")
WITNESS = ("first_offer", "previous_offer", "last_offer", "last_drain", "last_consume")


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(sample, origin):
    return [delta(sample[0], origin[1]), delta(sample[1], origin[0])]


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def state(words):
    lo, hi, cursor, status, mi = words
    return dict(count=[lo, hi], cursor=cursor, status=status, mi=mi)


def expected_reply(mask, connected):
    words = bytearray()
    for port in range(4):
        if not mask & (1 << port):
            words += b"\x00" + b"\xff" * 7
        elif connected & (1 << port):
            words += bytes((0xff, 1, 4, 1)) + bytes(4)
        else:
            words += bytes((0xff, 1, 0x84, 1))
            words += bytes(0x31 + 0x17 * port + 9 * i for i in range(4))
    words += b"\xfe" + bytes(31)
    return tuple(struct.unpack(">16I", words))


def probe(words, target, reply, ack, publication, valid):
    brackets = dict(zip(("prefix_last", "offer", "next_offer"),
                        (list(words[i:i + 2]) for i in range(0, 6, 2)), strict=True))
    states = {name: state(words[i:i + 5])
              for name, i in zip(STATUS_NAMES, range(6, 36, 5), strict=True)}
    last_busy, last_clear_mi, cursor, seen = words[36:40]
    endpoints = []
    for i in (40, 46):
        old, lo, hi, _, upper, lower = words[i:i + 6]
        endpoints.append(dict(last_old=old, first_new=[lo, hi], word=[upper, lower]))
    before, first, busy, irq, idle, after_ack = (states[key] for key in STATUS_NAMES)
    if valid:
        if (bool(before["mi"] & 2) != (not ack) or bool(after_ack["mi"] & 2) != (not ack)
                or idle["mi"] & 2 == 0 or idle["status"] & 0x1003 != 0x1000
                or idle["cursor"] != target + 56 or cursor != target + 56):
            raise ValueError("Invalid streaming probe completion")
        if publication and (seen != 3 or tuple(words[52:56]) != (*reply[:2], *reply[-2:])
                            or any(tuple(edge["word"]) != expected for edge, expected in
                                   zip(endpoints, (reply[:2], reply[-2:]), strict=True))):
            raise ValueError("Invalid repeated read publication words")
    r = dict(**brackets, **states, cursor=cursor, seen=seen, endpoints=endpoints,
             final_endpoint_words=list(words[52:56]), last_busy=last_busy, last_clear_mi=last_clear_mi)
    offer = brackets["offer"]
    if offer[0]:
        r["after_prefix"] = relative(offer, brackets["prefix_last"])
        if brackets["next_offer"][0]:
            r["next_from_offer"] = relative(brackets["next_offer"], offer)
        if idle["count"][1]:
            r["drain_from_offer"] = relative([last_busy or idle["count"][0], idle["count"][1]], offer)
        if busy["count"][1]:
            r["busy_from_offer"] = relative(busy["count"], offer)
        if irq["count"][1] and not before["mi"] & 2:
            r["assertion_from_offer"] = relative([last_clear_mi or offer[0], irq["count"][1]], offer)
        if publication and seen == 3:
            for edge in endpoints:
                edge["opening_from_offer"] = relative(edge["first_new"], offer)
                edge["publication_from_offer"] = relative([edge["last_old"] or offer[0], edge["first_new"][1]], offer)
    if valid and not publication:
        # The state visit reads cursor, STATUS and MI together. Keep the
        # actual idle sample aperture distinct from the possible clear edge.
        idle_sample = idle["count"]
        idle_close = [idle_sample[1], idle_sample[1]]
        r["idle_sample_from_offer"] = relative(idle_sample, offer)
        r["next_from_idle_sample"] = relative(brackets["next_offer"], idle_sample)
        r["next_from_idle_close"] = relative(brackets["next_offer"], idle_close)
    return r


def decode(raw):
    if len(raw) < HEADER.size or raw[:4] != b"SST1":
        raise ValueError("Invalid SST1 packet")
    (_, stride, trials, completed, failed, connected, unsupported, single, count, prefix, address,
     publication, code, offer_pc, consume_pc, length, cp0, masked, mi_mask, vi) = HEADER.unpack_from(raw)
    if (stride != ROW.size or trials != 14 or completed > trials
            or len(raw) != HEADER.size + trials * stride or connected > 15 or (count, prefix) != (500, 16)
            or publication != address + 128 or address & 7 or code & 31 or length > 0x400
            or not code <= offer_pc < consume_pc < code + length or masked & 1 or mi_mask & 2 or vi & 3):
        raise ValueError("Unexpected SST1 header")
    masks = (0, single, 15)
    rows = []
    for index in range(completed):
        w = ROW.unpack_from(raw, HEADER.size + index * stride)
        visit, ordinal = divmod(index, 7)
        if visit:
            ordinal = 6 - ordinal
        expect = (0, 2) if ordinal == 6 else (masks[ordinal // 2], ordinal % 2)
        if w[:3] != (visit, *expect):
            raise ValueError(f"Unexpected stream arm {index + 1}")
        mask, mode, flags = w[1:4]
        before, after = state(w[4:9]), state(w[9:14])
        times = dict(zip(WITNESS, (list(w[i:i + 2]) for i in range(14, 24, 2)), strict=True))
        early, idle, p4, iterations, mismatch, end = w[24:30]
        reply = w[30:46]
        if not flags:
            want_irq = mode == 0
            if (iterations != count or mismatch or p4 != reply[7] or reply != expected_reply(mask, connected)
                    or before["status"] & 3 or after["status"] & 3 or idle & 3
                    or bool(before["mi"] & 2) != want_irq or bool(after["mi"] & 2) != want_irq
                    or bool(after["status"] & 0x1000) != want_irq or after["cursor"] != address + 56):
                raise ValueError(f"Invalid streaming loop witness at arm {index + 1}")
        r = dict(visit=visit, selected=mask, mode=MODES[mode], flags=flags, before=before, after=after,
                 **times, early_status=early, idle_status=idle, p4=p4, iterations=iterations,
                 mismatch=mismatch, loop_end=end, reply=list(reply))
        if iterations:
            r.update(total=relative([end, end], times["first_offer"]),
                     last_drain_from_offer=relative(times["last_drain"], times["last_offer"]),
                     last_consume_from_offer=relative(times["last_consume"], times["last_offer"]),
                     last_drain_to_consume=relative(times["last_consume"], times["last_drain"]),
                     last_drain_to_loop_end=relative([end, end], times["last_drain"]))
        if iterations > 1:
            r["last_interoffer"] = relative(times["last_offer"], times["previous_offer"])
            r["first_to_last_offer"] = relative(times["last_offer"], times["first_offer"])
            r["mean_interoffer"] = [bound / (iterations - 1) for bound in r["first_to_last_offer"]]
        if mode != 2:
            r["state"] = probe(w[46:102], address, reply, mode == 1, False, not flags)
            r["publication"] = probe(w[102:], publication, reply, mode == 1, True, not flags)
        rows.append(r)
    return dict(sha256=sha256(raw).hexdigest(), trials=trials, completed=completed, failed=failed,
                connected=connected, unsupported=unsupported, single=single, iterations=count, prefix=prefix,
                address=address, publication_address=publication, code=code, offer_pc=offer_pc,
                consume_pc=consume_pc, code_bytes=length, cp0_status=cp0, masked_status=masked,
                mi_mask=mi_mask, vi_control=vi, rows=rows)


def key(row):
    return row["visit"], row["selected"], row["mode"]


def signed(row, prior):
    values = ("total", "mean_interoffer", "last_interoffer", "last_drain_from_offer",
              "last_consume_from_offer", "last_drain_to_consume", "last_drain_to_loop_end")
    out = {field: subtract(row[field], prior[field]) for field in values if field in row and field in prior}
    state, other_state = row.get("state", {}), prior.get("state", {})
    values = ("drain_from_offer", "idle_sample_from_offer", "next_from_idle_sample",
              "next_from_idle_close", "next_from_offer")
    if "next_from_idle_sample" in state and "next_from_idle_sample" in other_state:
        out["state"] = {field: subtract(state[field], other_state[field])
                        for field in values if field in state and field in other_state}
    return out


def compare(capture, refs=()):
    rows = {key(row): row for row in capture["rows"] if not row["flags"]}
    ack_minus_sticky, ports_minus_empty, quiet, references = [], [], [], []
    for (visit, mask, mode), row in rows.items():
        if mode == "quiet":
            continue
        empty = rows.get((visit, 0, mode))
        if mask and empty is not None:
            ports_minus_empty.append(dict(visit=visit, mask=mask, mode=mode, **signed(row, empty)))
        if mode == "ack" and (visit, mask, "sticky") in rows:
            ack_minus_sticky.append(dict(visit=visit, mask=mask, **signed(row, rows[visit, mask, "sticky"])))
        if (visit, 0, "quiet") in rows:
            quiet.append(dict(visit=visit, mask=mask, mode=mode, **signed(row, rows[visit, 0, "quiet"])))
    for reference in refs:
        if (reference["connected"], reference["single"]) == (capture["connected"], capture["single"]):
            matches = [dict(key=key(prior), **signed(rows[key(prior)], prior)) for prior in reference["rows"]
                       if not prior["flags"] and key(prior) in rows]
            references.append(dict(sha256=reference["sha256"], signed=matches))
    return dict(ack_minus_sticky=ack_minus_sticky, ports_minus_empty=ports_minus_empty,
                transfer_minus_quiet=quiet, capture_minus_reference=references)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="Require all guest checks and 14 arms")
    args = parser.parse_args()
    capture = decode(args.packet.read_bytes())
    capture["comparisons"] = compare(capture, [decode(path.read_bytes()) for path in args.reference])
    print(json.dumps(capture, indent=2))
    return int(args.check and (capture["completed"] != capture["trials"] or capture["failed"] != 0))


if __name__ == "__main__":
    raise SystemExit(main())
