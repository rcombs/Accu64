#!/usr/bin/env python3
"""Decode the #1494 SAM1 SP-local mixed absent-device timing scope."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">82I")
ROW = Struct(">28I")
ISSUERS = ("dmem", "cached")
LENGTHS = (64, 256)
SCHEDULES = ("interleaved", "grouped")
ARMS = ("local", "absent-load", "absent-mode", "absent-load-mode")
VISIT_ROWS = len(ARMS)
ROWS = VISIT_ROWS
STATES = ("sp", "pc", "full", "busy", "dpc", "mi", "irq", "ri_mode", "ri_config", "ri_select", "refresh",
          "vi", "h_start", "ai_control", "ai_len", "ai_status", "pi", "si")
CURRENT_MASK = 0x00C0C0C0


def elapsed(after, before):
    return (after - before) & 0xffffffff


def selectors(words):
    return dict(count=words[:2], mi=words[2], absent_backing=words[3:6],
                chips=[dict(type=t, mode=m, mode_masked=m & ~CURRENT_MASK)
                       for t, m in zip(words[6::2], words[7::2], strict=True)])


def summarize(rows):
    cohorts = {}
    for r in rows:
        key = r["visit"], r["issuer"], r["rounds"], r["schedule"]
        cohorts.setdefault(key, {})[r["arm"]] = r
    contrasts = []
    for (visit, issuer, rounds, schedule), arms in cohorts.items():
        if arms.keys() != set(ARMS):
            continue
        row = dict(visit=visit, issuer=issuer, rounds=rounds, schedule=schedule)
        for metric in ("elapsed", "through_sync"):
            local, load, mode, both = (arms[a][metric] for a in ARMS)
            row[metric] = dict(load_minus_local=load - local, mode_minus_local=mode - local,
                               both_minus_local=both - local, mode_with_load=both - load,
                               interaction=both + local - load - mode)
        contrasts.append(row)
    return dict(contrasts=contrasts)


def decode(raw):
    if len(raw) != HEADER.size + ROWS * ROW.size:
        raise ValueError("Invalid SAM1 packet size")
    words = HEADER.unpack_from(raw)
    magic, version, flags, count, complete, ram, revision, code_bytes, command, profile = words[:10]
    if (magic, version, count) != (0x53414d31, 2, ROWS) or complete > count or not 1 <= profile <= 8:
        raise ValueError("Invalid SAM1 header")
    pre, post = selectors(words[10:28]), selectors(words[28:46])
    which, rest = divmod(profile - 1, len(LENGTHS) * len(SCHEDULES))
    size, schedule = divmod(rest, len(SCHEDULES))
    rows, errors = [], []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        sequence, faults, rounds, entry, read, write, mode = w[:7]
        if not sequence:
            continue
        visit, arm = divmod(i, VISIT_ROWS)
        expected_seq = i + 1 if not visit else count - i % VISIT_ROWS
        if sequence != expected_seq or rounds != LENGTHS[size]:
            errors.append(f"row {i}: sequence or rounds")
        expected = (0xa4000a00 if not which else 0x801aa000,
                    0xa0be0804 if arm in (1, 3) else 0xa400012c,
                    0xa4000130,
                    0xa3f7fc0c if arm >= 2 else 0xa400013c)
        if (entry, read, write, mode) != expected:
            errors.append(f"row {i}: code or data addresses")
        opened, closed, ordered, loaded = w[9:13]
        rows.append(dict(visit=visit, issuer=ISSUERS[which], rounds=rounds, schedule=SCHEDULES[schedule],
                         arm=ARMS[arm], sequence=sequence, flags=faults, entry=entry, read=read, write=write,
                         mode=mode, outer=w[7:9], open=opened, close=closed, ordered=ordered, loaded=loaded,
                         elapsed=elapsed(closed, opened), tail=elapsed(ordered, closed),
                         through_sync=elapsed(ordered, opened), installed_before=w[13:18],
                         installed_after=w[18:23], stack_output=w[23],
                         local_stores=w[24:27], local_mode=w[27]))
    if complete == count and (len(rows) != count or (ram, revision, code_bytes, command) != (
        0x800000, 0x02020102, 0x100, 0xc6000000
    )):
        errors.append("Completed cohort header")
    return dict(sha256=sha256(raw).hexdigest(), flags=flags, count=count, complete=complete,
                ram=ram, revision=revision, code_bytes=code_bytes, mode_command=command, profile=profile,
                selectors_before=pre, selectors_after=post,
                opening=dict(zip(STATES, words[46:64], strict=True)),
                closing=dict(zip(STATES, words[64:], strict=True)), errors=errors, rows=rows,
                **summarize(rows))


def compare(current, reference):
    fields = ("visit", "issuer", "rounds", "schedule", "arm")
    previous = {tuple(r[f] for f in fields): r for r in reference["rows"]}
    rows = []
    for row in current["rows"]:
        key = tuple(row[f] for f in fields)
        if key in previous:
            ref = previous[key]
            rows.append(dict(key=key, signed_count=row["elapsed"] - ref["elapsed"],
                             signed_through_sync=row["through_sync"] - ref["through_sync"]))
    return dict(sha256=reference["sha256"], same_arm=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="require the guest to pass all arms")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    if args.reference:
        report["comparisons"] = [compare(report, decode(p.read_bytes())) for p in args.reference]
    print(json.dumps(report, indent=2))
    return bool(args.check and (report["flags"] or report["errors"] or report["complete"] != ROWS))


if __name__ == "__main__":
    raise SystemExit(main())
