#!/usr/bin/env python3
"""Decode RAW 1507 for the original and late parcel profiles."""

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
KINDS = ("local_read", "local_sham", "no_dma", "late_status", "register",
         "issue_before", "issue_after", "dry_before", "dry_after", "drain_tap", "dry_tap", "tag_sham_status")
DENSE_DELAYS = (0, *range(49, 68), 70)
RETIREMENT_CUTS = (16, 52, 56, 60, 64, 68, 72, 76, 80, 88, 96, 112)
LATE_CURSOR_CUTS = (16, 52, 64, 72, 96)
TAGGED_STATUS_CUTS = (64, 68, 72, 76, 80, 88, 96)
ORIGINAL_STATUS_CUTS = (16, 72, 96)
OBSERVERS = ("current", "dram", "rd_len", "status")
MARKERS = KINDS[:3]
ISSUE_MARKERS = KINDS[5:9]
DRY = ("no_dma", "dry_before", "dry_after", "dry_tap")
TAG_RESULTS = (*MARKERS, "late_status", "tag_sham_status")
SHAMS = ("local_sham", "tag_sham_status")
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
    yield from reciprocal(arms)


def late_schedule():
    arms = [(kind, 0, 0, "status", 0) for kind in ISSUE_MARKERS]
    for offset in OFFSETS:
        arms.extend((kind, offset, delay, "status", 0)
                    for delay, kind in product(DENSE_DELAYS, MARKERS[:2]))
        arms.append(("no_dma", offset, 0, "status", 0))
    arms.extend((kind, 0, 0, "status", age)
                for age, kind in product(RETIREMENT_CUTS, ("drain_tap", "dry_tap")))
    arms.extend((kind, 0, 0, observer, age)
                for age, observer, kind in product(LATE_CURSOR_CUTS, OBSERVERS[1:3], ("drain_tap", "dry_tap")))
    arms.extend((kind, 320, 58, "status", age)
                for age, kind in product(TAGGED_STATUS_CUTS, ("late_status", "tag_sham_status")))
    arms.extend(("register", 0, 0, "status", age) for age in ORIGINAL_STATUS_CUTS)
    yield from reciprocal(arms)


def reciprocal(arms):
    for visit, gates, order in ((0, GATES, arms), (1, reversed(GATES), arms[::-1])):
        for gate, arm in product(gates, order):
            yield visit, gate, *arm


def decode(raw, allow_failures=False):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated parcel header")
    (magic, version, ready, failed, complete, count, source, start, prefix, end,
     origin, control, vertical, line, launch, followup) = HEADER.unpack_from(raw)
    if version not in (1, 2) or (magic, ready, len(raw)) != (0x4d535035, 1, HEADER.size + count * ROW.size):
        raise ValueError("Invalid parcel packet version or length")
    if ((source, start, origin, control, vertical, line, launch, followup)
            != (0x279400, 0x270000, 0x1aed80, 0x13016, 0x002501ff, 192, 2048, 1024)
            or prefix != start + 1544 or end != prefix + 8):
        raise ValueError("Unexpected parcel workload or video geometry")
    plan = list(late_schedule() if version == 2 else schedule())
    order_score = failed & (BAD_PARCEL_ORDER | (0x8000 if version == 2 else 0))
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
        marker = kind in MARKERS or kind in ISSUE_MARKERS
        transfer = kind not in DRY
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
            tag_ok = (kind not in TAG_RESULTS or (result == 0 if kind in SHAMS else
                       result == word(offset) ^ 0xffffffff or (transfer and received)))
            signals_ok = (version == 1 or (not pre[3] & 0x180
                          and (kind == "register" or terminal[3] & 0x180 == 0x180)
                          and (transfer or terminal[:3] == pre[:3])))
            if not all((clocks_ok, beam_ok, writes_ok, edges_ok, finish_ok, tag_ok, signals_ok)) or any(w[49:52]):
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
        if version == 2:
            row["dry"] = not transfer
            if kind in TAG_RESULTS:
                # The shared post-offer SIG1 write precedes the programmed padding.
                row["rsp_slots_between_rd_len_and_load"] = max(1, delay)
            if observer == "status" and not marker:
                status_word = samples["tap"]["value"]
                row["status"] = dict(word=status_word, busy=bool(status_word & 4), halt=bool(status_word & 1),
                                     broke=bool(status_word & 2), before=bool(status_word & 0x80),
                                     after=bool(status_word & 0x100))
        rows.append(row)
    if not allow_failures:
        actual_score = late_score(rows) if version == 2 else score(rows)
        if actual_score != order_score:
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


def issue_brackets(rows):
    arms = {(r["visit"], r["scanout"], r["kind"]): r for r in rows
            if r["kind"] in ISSUE_MARKERS and not r["failed"]}
    pairs = []
    for visit, gate, (first, last) in product(range(2), GATES, (ISSUE_MARKERS[:2], ISSUE_MARKERS[2:])):
        before, after = arms.get((visit, gate, first)), arms.get((visit, gate, last))
        if before is None or after is None:
            continue
        a, b = before["tap_after_release"], after["tap_after_release"]
        matched = all(overlap(before[k], after[k]) for k in ("release_after_edge", "end_after_release"))
        pairs.append(dict(visit=visit, scanout=gate, dry=before["dry"], matched=matched,
                          sequences=[before["sequence"], after["sequence"]],
                          before_after_release=a, after_after_release=b,
                          adjacent_signals_envelope=[a[0], b[1]] if matched and a[0] <= b[1] else None,
                          after_minus_before=[b[0] - a[1], b[1] - a[0]]))
    return pairs


def late_score(rows):
    score = 0
    for visit, gate in product(range(2), GATES):
        arms = {(r["tail_bytes"], r["rsp_delay_slots"]): r for r in rows
                if r["visit"] == visit and r["scanout"] == gate and r["kind"] == "local_read"}
        if any(arms[off, DENSE_DELAYS[0]]["new_word"] or not arms[off, DENSE_DELAYS[-1]]["new_word"]
               for off in OFFSETS):
            score |= BAD_PARCEL_ORDER
    if any(r["adjacent_signals_envelope"] is None for r in issue_brackets(rows)):
        score |= 0x8000
    return score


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


def compare_late(packet, references):
    def key(row):
        return tuple(row[k] for k in ("visit", "scanout", "kind", "tail_bytes",
                                    "rsp_delay_slots", "observer", "planned_tap_after_release"))

    def signed(candidate, reference):
        return [candidate[0] - reference[1], candidate[1] - reference[0]]

    baselines = [{key(row): row for row in ref["rows"] if not row["failed"]} for ref in references]
    result = []
    for row in packet["rows"]:
        comparisons = []
        for reference, baseline in zip(references, baselines, strict=True):
            base = baseline.get(key(row))
            if base is None:
                continue
            comparable = all(overlap(row[k], base[k]) for k in ("release_after_edge", "end_after_release"))
            interval = row["tap_after_release"]
            hardware = base["tap_after_release"]
            measured = comparable and overlap(interval, hardware)
            observed = row["samples"]["tap"]["value"]
            physical = base["samples"]["tap"]["value"]
            comparisons.append(dict(physical_sha256=reference["sha256"], sequence=base["sequence"],
                                    release_and_end_match=comparable, tap_aperture_matches=measured,
                                    native_minus_physical_tap_age=signed(interval, hardware),
                                    physical_tap_value=physical, native_tap_value=observed,
                                    same_tap_value=observed == physical,
                                    physical_tag=base["new_word"], native_tag=row["new_word"]))
        result.append(dict(sequence=row["sequence"], comparisons=comparisons))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--allow-failures", action="store_true", help="Decode incomplete or differing captures")
    parser.add_argument("--reference", action="append", default=[], type=Path,
                        help="Compare late-profile rows with a qualified physical packet")
    args = parser.parse_args()
    references = [decode(path.read_bytes()) for path in args.reference]
    if any(ref["version"] != 2 for ref in references):
        parser.error("Expected late-profile reference packets")
    results = []
    for path in args.packets:
        packet = decode(path.read_bytes(), args.allow_failures)
        result = dict(path=str(path), **packet, transitions=transitions(packet["rows"]),
                      matched_read_sham=contrasts(packet))
        if packet["version"] == 2:
            result["issue_brackets"] = issue_brackets(packet["rows"])
        if references:
            if packet["version"] != 2:
                parser.error("Reference comparisons require late-profile captures")
            result["signed_comparisons"] = compare_late(packet, references)
        results.append(result)
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
