#!/usr/bin/env python3
"""Decode DTX1 and compare VI windows at matched nominal pixel phases."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_dcache_dense_word import decode_sample, elapsed, intersection
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">78I")
ROW = Struct(">45I")
OFFSETS = (0, 20, 28, 32, 36, 76, 80)
PREFIXES = (1, 2, 10)
WINDOWS = (0x006c02ec, 0x004c02cc)


def signed(word):
    return (word ^ 0x80000000) - 0x80000000


def cadence(words):
    first, next_line, bank = (words[i:i + 4] for i in range(0, 12, 4))
    if not any(words):
        return None
    if (first[2], next_line[2]) != (192, 194):
        return dict(first=first, next_line=next_line, bank=bank, period=None)
    return dict(first=first, next_line=next_line, bank=bank,
                period=[elapsed(first[1], next_line[0]), elapsed(first[0], next_line[1])],
                bank_age=[signed(elapsed(first[1], bank[0])), signed(elapsed(first[0], bank[1]))]
                if any(bank) else None)


def close_relation(period, age, beam):
    if period is None:
        return None
    # This observation follows the actual closing timestamp and SYNC.
    if beam == 192:
        return "before"
    if age[1] < period[0]:
        return "before-survey"
    if age[0] > period[1]:
        return "after-survey"
    return "overlap"


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DTX1 header")
    words = HEADER.unpack_from(raw)
    (magic, version, test_id, complete, expected, flags, stride, compact, shift,
     ticks, target, victim, origin, code, first_pc) = words[:15]
    if (magic, version, stride, shift) != (0x44545831, 1, ROW.size, 123):
        raise ValueError("Invalid DTX1 header")
    if (test_id, compact, expected) not in ((2522, 1, 4), (2415, 0, 336)):
        raise ValueError("Invalid DTX1 selection")
    if complete > expected or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Invalid DTX1 packet length")
    surveys = [cadence(words[i:i + 12]) for i in range(30, len(words), 12)]

    rows = []
    seen = set()
    for row in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, visible, dense, phase, failed, horizontal, ri_before, ri_after, mi_before,
         mi_after, evicted_first, evicted_last, eviction_errors, data_errors) = row[:14]
        sample = decode_sample(row[14:37])
        padding, clocks, start1, start2, end2, end3, untouched, shifted = row[37:]
        if max(visit, visible, dense, shifted) > 1 or phase >= len(OFFSETS):
            raise ValueError("Invalid DTX1 arm")
        lines = sample["lines"]
        key = visit, phase, dense, lines, shifted, visible
        if key in seen or (not failed and lines not in PREFIXES):
            raise ValueError("Duplicate or invalid DTX1 prefix")
        seen.add(key)
        opening, closing = sample["count"][:2]
        open_half = elapsed(start1, start2) - 1
        close_half = elapsed(closing, end2) - 1
        phase_valid = (open_half in (0, 1) and close_half in (0, 1)
                       and elapsed(start1, opening) == 4 and elapsed(closing, end3) == 3
                       and clocks == 2 * elapsed(opening, closing) + close_half - open_half)
        setup_valid = (horizontal == (WINDOWS[shifted] if visible else 0)
                       and padding == (32 if compact else OFFSETS[phase] + visit)
                       and (not compact or (visit, phase, dense, lines) == (0, 0, 0, 10))
                       and sample["programmed_age"] == 2553 - shifted * shift
                       and sample["programmed_line"] == 192 and sample["edge"][:2] == [190, 192])
        normalized = [age + shifted * shift for age in sample["opening_age"]]
        age_lo, age_hi = normalized
        close_age = [elapsed(stamp, closing) for stamp in reversed(sample["edge"][2:])]
        survey = surveys[0 if compact else 2 * shifted + visible]
        relation = close_relation(survey and survey["period"], close_age, sample["closing_beam"][0])
        rows.append(dict(visit=visit, phase_index=phase, padding=padding, shifted=bool(shifted),
                         visible=bool(visible), dense=bool(dense), flags=failed, horizontal=horizontal,
                         ri=[ri_before, ri_after], mi=[mi_before, mi_after], clocks=clocks,
                         eviction=[evicted_first, evicted_last], eviction_errors=eviction_errors,
                         data_errors=data_errors, untouched=untouched, phase_valid=phase_valid,
                         setup_valid=setup_valid, start_triplet=[start1, start2, opening],
                         close_triplet=[closing, end2, end3], halves=[open_half, close_half],
                         normalized_age=normalized,
                         normalized_clocks=[2 * age_lo + open_half - 1, 2 * age_hi + open_half],
                         close_age=close_age, close_relation=relation, **sample))
    return dict(sha256=sha256(raw).hexdigest(), id=test_id, compact=bool(compact),
                complete=complete, expected=expected, flags=flags, ticks=ticks, shift=shift,
                target=target, victim=victim, origin=origin, code=code,
                store_pc=[first_pc, first_pc + 16], vi=words[15:29], scan_hash=words[29],
                cadence=surveys, rows=rows)


def comparisons(report):
    groups = {}
    for row in report["rows"]:
        if row["flags"] or not row["phase_valid"] or not row["setup_valid"]:
            continue
        key = row["visit"], row["padding"], row["dense"]
        groups.setdefault(key, {})[row["lines"], row["shifted"], row["visible"]] = row
    for (visit, padding, dense), arms in groups.items():
        for start, end in ((None, 1), (None, 2), (None, 10), (1, 2), (2, 10)):
            end_rows = [arms.get((end, t, v)) for t in (False, True) for v in (False, True)]
            start_rows = [] if start is None else [
                arms.get((start, t, v)) for t in (False, True) for v in (False, True)]
            rows = end_rows + start_rows
            if any(row is None for row in rows):
                continue
            clocks = [row["clocks"] for row in end_rows]
            if start_rows:
                clocks = [n - m["clocks"] for n, m in zip(clocks, start_rows, strict=True)]
            cu, vu, ct, vt = clocks
            excess = vu - cu, vt - ct
            yield dict(visit=visit, padding=padding, dense=dense, prefixes=[start, end],
                       clocks=clocks, visible_minus_closed=excess,
                       translated_minus_unshifted=excess[1] - excess[0],
                       normalized_age=intersection(*(r["normalized_age"] for r in rows)),
                       normalized_clocks=intersection(*(r["normalized_clocks"] for r in rows)),
                       close_age=[r["close_age"] for r in end_rows],
                       close_relation=[r["close_relation"] for r in end_rows],
                       closing_beam=[r["closing_beam"][0] for r in end_rows])


def check(report):
    if (report["flags"] or report["complete"] != report["expected"]
            or any(r["flags"] or not r["phase_valid"] or not r["setup_valid"]
                   for r in report["rows"])):
        raise ValueError("Incomplete or failing DTX1 visits")
    surveys = report["cadence"][:1] if report["compact"] else report["cadence"]
    if any(not c or not c["period"] for c in surveys):
        raise ValueError("Missing DTX1 line transition")
    primary = [c for c in report["comparisons"] if c["prefixes"][0] is None]
    if len(primary) * 4 != report["expected"] or any(c["normalized_age"] is None for c in primary):
        raise ValueError("Unmatched DTX1 launches")
    if "mailbox" in report:
        kind, value, lo, hi = report["mailbox"]["result"]
        if kind != 8 or not signed(lo) <= signed(value) <= signed(hi):
            raise ValueError("Failing DTX1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        mailbox = None
        if raw.startswith(MAILBOX_MAGIC):
            mailbox, raw = decode_mailbox(raw)
        report = decode(raw)
        if mailbox is not None:
            report["mailbox"] = mailbox
        report["comparisons"] = list(comparisons(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
