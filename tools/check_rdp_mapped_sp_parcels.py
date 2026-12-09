#!/usr/bin/env python3
"""Decode and check RAW 1507 after RUN 1507 parcels."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_rdp_mapped_sp_phase import GATES, HEADER, diff, overlap, relative, word

ROW = struct.Struct(">7I2i48I")
OFFSETS = (128, 256, 320)
DELAYS = (0, 4, 8, 12, 16, 22, 25, 28, 34, 37, 40, 43, 46, 70)
CUTS = (16, 24, 32, 40, 44, 48, 52, 60, 72, 96)
KINDS = ("local_read", "local_sham", "no_dma", "late_status", "register")
OBSERVERS = ("current", "dram", "rd_len", "status")
MARKERS = KINDS[:3]
BAD_PARCEL_ORDER = 0x4000
SAMPLES = ("previous_beam", "edge", "release", "first_end", "tap",
           "after_beam", "full_sync", "dp")


def schedule():
    arms = []
    for offset in OFFSETS:
        arms.extend((kind, offset, delay, "status", 0)
                    for delay, kind in product(DELAYS, MARKERS[:2]))
        arms.append(("no_dma", offset, 0, "status", 0))
        arms.extend(("late_status", offset, delay, "status", 144)
                    for delay in (0, 16, 70))
    arms.extend(("register", 0, 0, observer, age)
                for age, observer in product(CUTS, OBSERVERS[1:]))
    for visit, gates, order in ((0, GATES, arms), (1, reversed(GATES), arms[::-1])):
        for gate, arm in product(gates, order):
            yield visit, gate, *arm


def decode(raw, allow_failures=False):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated parcel header")
    (magic, version, ready, failed, complete, count, source, start, prefix, end,
     origin, control, vertical, line, launch, followup) = HEADER.unpack_from(raw)
    if (magic, version, ready, len(raw)) != (0x4d535035, 1, 1, HEADER.size + count * ROW.size):
        raise ValueError("Invalid parcel packet version or length")
    if ((source, start, origin, control, vertical, line, launch, followup)
            != (0x279400, 0x270000, 0x1aed80, 0x13016, 0x002501ff, 192, 2048, 1024)
            or prefix != start + 1544 or end != prefix + 8):
        raise ValueError("Unexpected parcel workload or video geometry")
    plan = list(schedule())
    order_score = failed & BAD_PARCEL_ORDER
    if count > len(plan) or (not allow_failures and
                            (failed != order_score or complete != len(plan) or count != len(plan))):
        raise ValueError(f"Guest failure {failed:#x}, {complete}/{count} complete")
    rows = []
    for w, (visit, gate, kind, offset, delay, observer, age) in zip(
            ROW.iter_unpack(raw[HEADER.size:]), plan[:count], strict=True):
        sequence = len(rows) + 1
        if w[:1] + w[2:9] + w[52:54] != (
                sequence, visit, KINDS.index(kind), GATES[gate], 1,
                OBSERVERS.index(observer), -96, age, offset, delay):
            raise ValueError(f"Visit {sequence}: unexpected arm metadata")
        samples = {label: dict(count=list(w[i:i + 2]), value=w[i + 2])
                   for label, i in zip(SAMPLES, range(9, 33, 3), strict=True)}
        pre, terminal = w[33:37], w[37:42]
        before, pre_ack_sp, ack_sp, opening, final, status, ack_dp = w[42:49]
        result, mask, entry_cause = w[54:]
        beam = [samples["previous_beam"]["count"][0], samples["edge"]["count"][1]]
        release, offer, tap, append, irq = (samples[x]["count"] for x in (
            "release", "first_end", "tap", "full_sync", "dp"))
        marker = kind in MARKERS
        transfer = kind != "no_dma"
        received = None
        if kind in ("local_read", "late_status", "no_dma"):
            received = result == word(offset)
        if not w[1]:
            clocks_ok = all(0 <= diff(s["count"][1], s["count"][0]) < 100_000
                            for s in samples.values())
            beam_ok = tuple(samples[x]["value"] & 0x3fe for x in (
                "previous_beam", "edge", "after_beam")) == (190, 192, 192)
            writes_ok = tuple(samples[x]["value"] for x in (
                "release", "first_end", "full_sync")) == (1, prefix, end)
            edges_ok = (mask == 1 and not entry_cause & 0x400 and pre_ack_sp & 1
                        and not ack_sp & 1 and not before & 32
                        and samples["dp"]["value"] & 32 and not ack_dp & 32
                        and (not marker or samples["tap"]["value"] & 0x400))
            finish_ok = (start <= opening <= prefix and opening % 8 == 0 and final == end
                         and not status & 0x742 and terminal[3] & 15 == 3 and terminal[4] == 0
                         and (not transfer or terminal[:3] == (0x540, source + 320, 0xff8)))
            tag_ok = (kind == "register" or (result == 0 if kind == "local_sham" else
                       result == word(offset) ^ 0xffffffff or (transfer and received)))
            if not all((clocks_ok, beam_ok, writes_ok, edges_ok, finish_ok, tag_ok)) or any(w[49:52]):
                raise ValueError(f"Visit {sequence}: raw guard, interrupt, timing or payload mismatch")
        row = dict(sequence=sequence, failed=w[1], visit=visit, scanout=gate, kind=kind,
                   tail_bytes=offset, rsp_delay_slots=delay, observer="cause_ip2" if marker else observer,
                   planned_tap_after_release=None if marker else age, samples=samples,
                   release_after_edge=relative(release, beam), end_after_edge=relative(offer, beam),
                   end_after_release=relative(offer, release), tap_after_release=relative(tap, release),
                   tap_after_edge=relative(tap, beam), tap_after_end=relative(tap, offer),
                   dp_after_full_sync=relative(irq, append), result=result, new_word=received,
                   sp_initial=pre, sp_terminal=terminal, mi_mask=mask, entry_cause=entry_cause,
                   mi_before_full_sync=before, mi_before_sp_ack=pre_ack_sp, mi_after_sp_ack=ack_sp,
                   current_before_full_sync=opening, terminal_current=final, terminal_status=status,
                   mi_after_dp_ack=ack_dp, errors=w[49:52])
        rows.append(row)
    if not allow_failures and score(rows) != order_score:
        raise ValueError("Guest parcel order score disagrees with packet")
    return dict(sha256=sha256(raw).hexdigest(), version=version, failed=failed, complete=complete,
                source=source, start=start, prefix_end=prefix, final_end=end, vi_origin=origin, rows=rows)


def score(rows):
    for visit, scanout in product(range(2), GATES):
        arms = {(r["tail_bytes"], r["rsp_delay_slots"]): r for r in rows
                if r["visit"] == visit and r["scanout"] == scanout and r["kind"] == "local_read"}
        if any(arms[off, DELAYS[0]]["new_word"] or not arms[off, DELAYS[-1]]["new_word"]
               for off in OFFSETS):
            return BAD_PARCEL_ORDER
        for n in DELAYS[1:-1]:
            first, last = arms[OFFSETS[0], n], arms[OFFSETS[-1], n]
            if first["new_word"] and not last["new_word"] and all(
                    overlap(first[key], last[key]) for key in (
                        "end_after_edge", "end_after_release", "tap_after_edge", "tap_after_end")):
                break
        else:
            return BAD_PARCEL_ORDER
    return 0


def transitions(rows):
    result = []
    for visit, gate, offset in product(range(2), GATES, OFFSETS):
        sweep = sorted((row for row in rows if not row["failed"] and row["kind"] == "local_read"
                        and (row["visit"], row["scanout"], row["tail_bytes"]) == (visit, gate, offset)),
                       key=lambda row: row["rsp_delay_slots"])
        old = [row for row in sweep if not row["new_word"]]
        new = [row for row in sweep if row["new_word"]]

        def stamp(row):
            return dict(sequence=row["sequence"], rsp_delay_slots=row["rsp_delay_slots"],
                        marker_after_release=row["tap_after_release"])

        result.append(dict(visit=visit, scanout=gate, tail_bytes=offset,
                           greatest_old_delay=stamp(old[-1]) if old else None,
                           least_new_delay=stamp(new[0]) if new else None))
    return result


def contrasts(packet):
    rows = packet["rows"]
    def key(r):
        return r["visit"], r["scanout"], r["tail_bytes"], r["rsp_delay_slots"]

    shams = {key(r): r for r in rows if r["kind"] == "local_sham" and not r["failed"]}
    pairs = []
    for r in rows:
        if r["kind"] != "local_read" or r["failed"]:
            continue
        sham = shams.get(key(r))
        if sham and all(overlap(r[k], sham[k]) for k in (
                "release_after_edge", "end_after_edge", "end_after_release")):
            read, ref = r["tap_after_release"], sham["tap_after_release"]
            pairs.append(dict(visit=r["visit"], scanout=r["scanout"], tail_bytes=r["tail_bytes"],
                              rsp_delay_slots=r["rsp_delay_slots"], new_word=r["new_word"],
                              local_read=read, sham=ref,
                              marker_read_minus_sham=[read[0] - ref[1], read[1] - ref[0]]))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--allow-failures", action="store_true", help="Decode incomplete scout captures")
    args = parser.parse_args()
    results = []
    for path in args.packets:
        packet = decode(path.read_bytes(), args.allow_failures)
        results.append(dict(path=str(path), **packet, transitions=transitions(packet["rows"]),
                            matched_read_sham=contrasts(packet)))
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
