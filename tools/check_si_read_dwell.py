#!/usr/bin/env python3
"""Decode SST2 ordinal, idle dwell, and uncached-result-read comparisons."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_si_read_stream import delta, expected_reply, relative, state, subtract

HEADER = struct.Struct(">50I")
ROW = struct.Struct(">61I")
ORDINALS = (1, 2, 3, 16)
DWELLS = (0, 512, 1024, 2048, 781250, 1024)
TAPS = ("busy", "mi", "beat")
ARMS = 2 * len(DWELLS) * len(ORDINALS) * len(TAPS)


def prepared(mask):
    payload = bytearray(struct.pack(">16I", *expected_reply(mask, 0)))
    for port in range(4):
        if mask & (1 << port):
            payload[8 * port + 2] = 4
    payload[-1] = 1
    return list(struct.unpack(">16I", payload))


def decode(raw):
    if len(raw) != HEADER.size + 2 * ARMS * ROW.size or raw[:4] != b"SST2":
        raise ValueError("Invalid SST2 packet")
    h = HEADER.unpack_from(raw)
    (_, stride, trials, completed, failed, connected, unsupported, address, final_address,
     code, issue_pc, poll_pc, consume_pc, code_bytes, status, mi, vi, ai_len) = h[:18]
    if (stride != ROW.size or trials != 2 * ARMS or completed > trials or
            final_address != address + 128 or (code, issue_pc, poll_pc, consume_pc) !=
            (0x8020f000, 0x8020f07c, 0x8020f0a8, 0x8020f0d4) or
            not 384 < code_bytes <= 1024 or status & 1 or mi & 2 or vi & 3):
        raise ValueError("Invalid SST2 header")
    uploads = [list(h[18:34]), list(h[34:50])]
    if completed and (connected != 15 or unsupported or uploads != [prepared(0), prepared(15)]):
        raise ValueError("Invalid SST2 input or packet images")
    rows = []
    for i in range(completed):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, mask, ordinal, profile, flags, upload_done = w[:6]
        step = i if i < ARMS else 2 * ARMS - i - 1
        step, tap = divmod(step, len(TAPS))
        step, ord_index = divmod(step, len(ORDINALS))
        mask_index, dwell_index = divmod(step, len(DWELLS))
        before, after = state(w[6:11]), state(w[11:16])
        loop, reply = w[16:45], w[45:]
        first_status, previous_offer, offer, drain, consume = (
            list(loop[slot:slot + 2]) for slot in range(0, 10, 2))
        early_status, idle_status, p4, iterations, mismatch, end = loop[10:16]
        due, copy, tap_kind, previous_idle, work_lo, work_hi, copy_sum, mi_before_ack = loop[16:24]
        negative, edge_lo, edge_hi, edge_upper, edge_lower = loop[24:]
        expected_case = (int(i >= ARMS), 15 * mask_index, ORDINALS[ord_index], dwell_index,
                         DWELLS[dwell_index], int(dwell_index == len(DWELLS) - 1), tap)
        if (visit, mask, ordinal, profile, due, copy, tap_kind) != expected_case:
            raise ValueError(f"Unexpected SST2 arm {i + 1}")
        row = dict(visit=visit, mask=mask, ordinal=ordinal, profile=profile, requested_dwell=due,
                   copy=bool(copy), tap=TAPS[tap], flags=flags, upload_done=upload_done,
                   before=before, after=after, first_status=first_status, previous_offer=previous_offer,
                   offer=offer, drain=drain, consume=consume, early_status=early_status,
                   idle_status=idle_status, p4=p4, iterations=iterations, mismatch=mismatch, loop_end=end,
                   previous_idle=previous_idle, activity=[work_lo, work_hi], copy_sum=copy_sum,
                   mi_before_ack=mi_before_ack, last_negative=negative, first_positive=[edge_lo, edge_hi],
                   tap_words=[edge_upper, edge_lower], reply=list(reply))
        if not flags:
            if (iterations != ordinal or mismatch or p4 != reply[7] or reply != expected_reply(mask, connected)
                    or not early_status & 3 or idle_status & 0x1003 != 0x1000
                    or before["mi"] & 2 or before["status"] & 0x1003 or
                    after["mi"] & 2 or after["status"] & 0x1003 or
                    not mi_before_ack & 2 or after["cursor"] != final_address + 56):
                raise ValueError(f"Invalid SST2 witness at arm {i + 1}")
            row["upload_to_offer"] = relative(offer, [upload_done, upload_done])
            row["busy_from_offer"] = relative(first_status, offer)
            row["drain_from_offer"] = relative(drain, offer)
            row["idle_seen_from_offer"] = relative([drain[1], drain[1]], offer)
            row["consume_from_offer"] = relative(consume, offer)
            if ordinal > 1:
                row["elapsed_idle"] = relative(offer, [previous_idle, previous_idle])
                row["drain_from_previous_idle"] = relative(drain, [previous_idle, previous_idle])
                row["activity_count"] = delta(work_hi, work_lo)
                row["interoffer"] = relative(offer, previous_offer)
                if row["elapsed_idle"][0] < due or copy_sum != ((sum(reply) & 0xffffffff) if copy else 0):
                    raise ValueError(f"Invalid SST2 dwell or preceding result at arm {i + 1}")
            if tap:
                row["edge_from_offer"] = relative([negative, edge_hi], offer)
                if (not 0 <= delta(edge_hi, edge_lo) < 131072 or
                        (tap == 1 and not edge_lower & 2) or (tap == 2 and (edge_upper or edge_lower))):
                    raise ValueError(f"Invalid SST2 edge witness at arm {i + 1}")
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), trials=trials, completed=completed, failed=failed,
                connected=connected, unsupported=unsupported, address=address, final_address=final_address,
                code=code, issue_pc=issue_pc, poll_pc=poll_pc, consume_pc=consume_pc, code_bytes=code_bytes,
                cp0_status=status, mi_mask=mi, vi_control=vi, ai_len=ai_len, uploads=uploads, rows=rows)


def key(row):
    return tuple(row[field] for field in ("visit", "mask", "ordinal", "profile", "tap"))


def signed(row, reference):
    fields = ("busy_from_offer", "drain_from_offer", "idle_seen_from_offer", "edge_from_offer",
              "consume_from_offer", "elapsed_idle", "drain_from_previous_idle", "upload_to_offer", "interoffer")
    result = {field: subtract(row[field], reference[field]) for field in fields
              if field in row and field in reference}
    if "elapsed_idle" in result:
        result["idle_overlap"] = result["elapsed_idle"][0] <= 0 <= result["elapsed_idle"][1]
    return result


def comparisons(capture, references):
    rows = {key(row): row for row in capture["rows"] if not row["flags"]}
    pairs, replay = [], []
    for (visit, mask, ordinal, profile, tap), row in rows.items():
        compare_to = {}
        if ordinal > 1:
            compare_to["minus_first"] = (visit, mask, 1, profile, tap)
            if profile and not row["copy"]:
                compare_to["quiet_minus_short"] = (visit, mask, ordinal, 0, tap)
            if row["copy"]:
                compare_to["copy_minus_quiet"] = (visit, mask, ordinal, DWELLS.index(row["requested_dwell"]), tap)
        if mask:
            compare_to["four_minus_zero"] = (visit, 0, ordinal, profile, tap)
        if tap != "busy":
            compare_to["observer_minus_busy"] = (visit, mask, ordinal, profile, "busy")
        for name, control in compare_to.items():
            if control in rows:
                pairs.append(dict(kind=name, arm=key(row), control=control, **signed(row, rows[control])))
    for reference in references:
        if reference["uploads"] != capture["uploads"] or reference["connected"] != capture["connected"]:
            continue
        replay.append(dict(sha256=reference["sha256"], signed=[
            dict(arm=key(row), **signed(rows[key(row)], row)) for row in reference["rows"]
            if not row["flags"] and key(row) in rows
        ]))
    return dict(paired=pairs, capture_minus_reference=replay)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="Require all guarded visits")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["comparisons"] = comparisons(packet, [decode(path.read_bytes()) for path in args.reference])
    print(json.dumps(packet, indent=2))
    return int(args.check and (packet["completed"] != packet["trials"] or packet["failed"] != 0))


if __name__ == "__main__":
    raise SystemExit(main())
