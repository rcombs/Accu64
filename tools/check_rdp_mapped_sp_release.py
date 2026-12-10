#!/usr/bin/env python3
"""Decode the #1507 idle RSP release-phase profile and paired intervals."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">16I")
ROW = struct.Struct(">61I")
SAMPLES = ("previous_beam", "edge", "release", "end", "tap", "after_beam", "append", "dp")
OBSERVERS = ("before_rd_len", "after_rd_len", "late_signal", "busy")
PHASES = 32
ARMS = PHASES * 2 * len(OBSERVERS)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(when, origin):
    return [delta(when[0], origin[1]), delta(when[1], origin[0])]


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def sample(words, offset):
    return dict(count=list(words[offset:offset + 2]), value=words[offset + 2])


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def decode(raw):
    header = HEADER.unpack_from(raw)
    magic, version, ready, failed, complete, count, source, start, prefix, end, origin, control, v_start, line, launch, followup = header
    if (magic, version, ready) != (0x4d535236, 1, 1) or count > 2 * ARMS or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid release-phase packet header or length")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        sequence, failures, visit, _, horizontal, mode, observer, end_phase, _ = words[:9]
        phase, next_count, polls, mask, entry_cause = words[52:57]
        expected_visit, arm = divmod(index, ARMS)
        if expected_visit:
            arm = ARMS - 1 - arm
        expected_phase, arm = divmod(arm, 2 * len(OBSERVERS))
        expected_mode, expected_observer = divmod(arm, len(OBSERVERS))
        if (sequence, visit, horizontal, phase, mode, observer, delta(end_phase, 0)) != (
                index + 1, expected_visit, 0, expected_phase, expected_mode, expected_observer, -96):
            raise ValueError(f"Invalid release-phase visit {index + 1}")
        samples = {name: sample(words, 9 + i * 3) for i, name in enumerate(SAMPLES)}
        previous = sample(words, 57)
        tap = samples["tap"]
        release = samples["release"]["count"]
        offer = samples["end"]["count"]
        edge = [samples["previous_beam"]["count"][0], samples["edge"]["count"][1]]
        half = delta(next_count, release[0])
        actual_phase = (2 * release[0] + half) % PHASES
        observed = bool(tap["value"] & (4 if observer == 3 else 0x400))
        event = relative([previous["count"][0], tap["count"][1]], release) if observed else None
        rows.append(dict(sequence=sequence, failures=failures, visit=visit, dma=bool(mode),
                         observer=OBSERVERS[observer], phase=phase, actual_phase=actual_phase,
                         count_half=half, release_next=next_count, end_next=words[60], polls=polls,
                         samples=samples, previous_poll=previous, event_after_release=event,
                         tap_after_release=relative(tap["count"], release),
                         release_after_end=relative(release, offer), end_after_edge=relative(offer, edge),
                         release_after_edge=relative(release, edge), mi_mask=mask, entry_cause=entry_cause,
                         sp_initial=list(words[33:37]), sp_terminal=list(words[37:42]),
                         mi_before_append=words[42], mi_before_sp_ack=words[43], mi_after_sp_ack=words[44],
                         current_before_append=words[45], terminal_current=words[46], terminal_status=words[47],
                         mi_after_dp_ack=words[48], source_payload_guard_errors=list(words[49:52])))
    if complete != sum(not row["failures"] for row in rows):
        raise ValueError("Release-phase completion count disagrees with the packet")
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, complete=complete,
                source=source, start=start, prefix_end=prefix, final_end=end, origin=origin,
                vi_control=control, v_start=v_start, line=line, launch=launch, followup=followup, rows=rows)


def key(row):
    return row["visit"], row["phase"], row["observer"], row["dma"]


def matched(a, b):
    return (a["phase"] == a["actual_phase"] == b["phase"] == b["actual_phase"]
            and all(overlap(a[field], b[field]) for field in ("release_after_end", "end_after_edge")))


def comparisons(packet, references):
    rows = packet["rows"]
    index = {key(row): row for row in rows if not row["failures"]}
    pairs = []
    issue = []
    for k, row in index.items():
        a = row["event_after_release"]
        dma = index.get((*k[:3], True))
        if not row["dma"] and dma is not None:
            paired = matched(row, dma)
            b = dma["event_after_release"]
            pairs.append(dict(visit=k[0], phase=k[1], observer=k[2], dry_sequence=row["sequence"],
                              dma_sequence=dma["sequence"], launch_overlaps=paired,
                              dma_minus_dry_event=difference(b, a) if paired and a and b else None))
        if row["observer"] == "before_rd_len":
            after = index.get((*k[:2], "after_rd_len", k[3]))
            if after is not None:
                paired = matched(row, after)
                b = after["event_after_release"]
                issue.append(dict(visit=k[0], phase=k[1], dma=k[3], launch_overlaps=paired,
                                  before_sequence=row["sequence"], after_sequence=after["sequence"],
                                  signal_envelope=[a[0], b[1]] if paired and a and b and a[0] <= b[1] else None,
                                  after_minus_before=difference(b, a) if paired and a and b else None))
    compared = []
    for reference in references:
        by_key = {key(row): row for row in reference["rows"] if not row["failures"]}
        for row in rows:
            ref = by_key.get(key(row))
            if ref is None or not matched(row, ref):
                continue
            a, b = row["event_after_release"], ref["event_after_release"]
            compared.append(dict(reference=reference["sha256"], sequence=row["sequence"],
                                 reference_sequence=ref["sequence"], observer=row["observer"],
                                 event_observed=bool(a), reference_observed=bool(b),
                                 event_minus_reference=difference(a, b) if a and b else None))
    return dict(pairs=pairs, issue_pairs=issue, reference_comparisons=compared)


def report(packet, summary, references):
    rows = packet["rows"]
    context = {key: value for key, value in packet.items() if key != "rows"}
    tallies = {}
    for arm in OBSERVERS:
        for dma in (False, True):
            group = [r for r in rows if r["observer"] == arm and r["dma"] == dma]
            events = [r["event_after_release"] for r in group if r["event_after_release"]]
            tallies[arm + ("_dma" if dma else "_dry")] = dict(
                visits=len(group), observed=len(events),
                event_after_release=[min(e[0] for e in events), max(e[1] for e in events)] if events else None,
                phases_matched=sum(r["phase"] == r["actual_phase"] for r in group))
    context.update(tallies=tallies, failure_counts=dict(Counter(r["failures"] for r in rows)))
    if not summary:
        context.update(rows=rows, **comparisons(packet, references))
    return context

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--allow-failures", action="store_true", help="Keep partial or differing packets")
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    references = [decode(path.read_bytes()) for path in args.reference]
    if any(p["failed"] or p["complete"] != 2 * ARMS for p in references):
        parser.error("Reference packets must contain a complete passing sweep")
    results = [report(decode(path.read_bytes()), args.summary, references) for path in args.packets]
    print(json.dumps(results, indent=2))
    if not args.allow_failures and any(r["failed"] or r["complete"] != 2 * ARMS for r in results):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
