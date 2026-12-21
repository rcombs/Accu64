#!/usr/bin/env python3
"""Decode the #1494 absent-device, MI gate and SP-local timing scopes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">82I")
ROW = Struct(">28I")
GATE_ROW = Struct(">68I")
PHASED_GATE_ROW = Struct(">72I")
ORDER_HEADER = Struct(">46I")
ORDER_ROW = Struct(">58I")
ISSUERS = ("dmem", "cached")
LENGTHS = (64, 256)
SCHEDULES = ("interleaved", "grouped")
ARMS = ("local", "absent-load", "absent-mode", "absent-load-mode")
GATE_ARMS = ("mi", "dmem-store", "no-store")
ORDER_ARMS = ("sham", "store-only", "load-only", "store-load")
ORDER_BANKS = ("dmem", "imem")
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


def summarize(rows, names):
    cohorts = {}
    for r in rows:
        key = r["visit"], r["issuer"], r["rounds"], r["schedule"]
        cohorts.setdefault(key, {})[r["arm"]] = r
    contrasts = []
    for (visit, issuer, rounds, schedule), arms in cohorts.items():
        if arms.keys() != set(names):
            continue
        row = dict(visit=visit, issuer=issuer, rounds=rounds, schedule=schedule)
        lead = arms[names[0]].get("lead")
        if lead is not None:
            row["lead"] = lead
        for metric in ("elapsed", "through_sync"):
            if names == GATE_ARMS:
                mi, dmem, no_store = (arms[a][metric] for a in names)
                row[metric] = dict(mi_minus_no_store=mi - no_store, dmem_minus_no_store=dmem - no_store,
                                   mi_minus_dmem=mi - dmem)
            else:
                local, load, mode, both = (arms[a][metric] for a in names)
                row[metric] = dict(load_minus_local=load - local, mode_minus_local=mode - local,
                                   both_minus_local=both - local, mode_with_load=both - load,
                                   interaction=both + local - load - mode)
        contrasts.append(row)
    return dict(contrasts=contrasts)


def decode(raw):
    if raw[:4] == b"SMO1":
        return decode_order(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Invalid SAM1 packet size")
    words = HEADER.unpack_from(raw)
    magic, version, flags, count, complete, ram, revision, code_bytes, command, profile = words[:10]
    gate = version in (3, 4) and profile == 9
    phased = gate and version == 4
    row_format = PHASED_GATE_ROW if phased else GATE_ROW if gate else ROW
    arms = GATE_ARMS if gate else ARMS
    visits = 4 if phased else 2
    expected_count = len(ISSUERS) * visits * len(arms) if gate else ROWS
    if (magic != 0x53414d31 or (not gate and (version != 2 or not 1 <= profile <= 8))
            or count != expected_count or complete > count):
        raise ValueError("Invalid SAM1 header")
    if len(raw) != HEADER.size + count * row_format.size:
        raise ValueError("Invalid SAM1 packet size")
    pre, post = selectors(words[10:28]), selectors(words[28:46])
    which, rest = divmod(profile - 1, len(LENGTHS) * len(SCHEDULES))
    size, schedule = divmod(rest, len(SCHEDULES))
    rows, errors = [], []
    for i, w in enumerate(row_format.iter_unpack(raw[HEADER.size:])):
        sequence, faults, rounds, entry, read, write, mode = w[:7]
        if not sequence:
            continue
        cohort, arm = divmod(i, len(arms))
        if gate:
            which, visit = divmod(cohort, visits)
            size, schedule = 0, 0
            expected = (0xa4000a00 if not which else 0x801aa000, 0xa400012c, 0xa4000130, 0xa400013c)
        else:
            visit = cohort
            expected = (0xa4000a00 if not which else 0x801aa000,
                        0xa0be0804 if arm in (1, 3) else 0xa400012c,
                        0xa4000130,
                        0xa3f7fc0c if arm >= 2 else 0xa400013c)
        expected_seq = cohort * len(arms) + (len(arms) - arm if visit & 1 else arm + 1)
        if sequence != expected_seq or rounds != LENGTHS[size]:
            errors.append(f"row {i}: sequence or rounds")
        if (entry, read, write, mode) != expected:
            errors.append(f"row {i}: code or data addresses")
        opened, closed, ordered, loaded = w[9:13]
        row = dict(visit=visit, issuer=ISSUERS[which], rounds=rounds, schedule=SCHEDULES[schedule],
                   arm=arms[arm], sequence=sequence, flags=faults, entry=entry, read=read, write=write,
                   mode=mode, outer=w[7:9], open=opened, close=closed, ordered=ordered, loaded=loaded,
                   elapsed=elapsed(closed, opened), tail=elapsed(ordered, closed),
                   through_sync=elapsed(ordered, opened), installed_before=w[13:18],
                   installed_after=w[18:23], stack_output=w[23], local_stores=w[24:27], local_mode=w[27])
        if gate:
            targets = (0xa4300000, 0xa4300000) if arm == 0 else (0xa4000138, 0xa4000154)
            if w[28:30] != targets:
                errors.append(f"row {i}: gate destinations")
            row.update(gate_addresses=w[28:30], gate_sinks=w[30:32],
                       before=dict(zip(STATES, w[32:50], strict=True)),
                       after=dict(zip(STATES, w[50:68], strict=True)))
        if phased:
            lead, lo, hi, bank = w[68:72]
            if lead != (384 if visit < 2 else 1792):
                errors.append(f"row {i}: launch lead")
            row.update(lead=lead, bank_edge=(lo, hi, bank), after_edge=elapsed(opened, hi))
        rows.append(row)
    if complete == count and (len(rows) != count or (ram, revision, code_bytes, command) != (
        0x800000, 0x02020102, 0x100, 0xc6000000
    )):
        errors.append("Completed cohort header")
    return dict(sha256=sha256(raw).hexdigest(), flags=flags, count=count, complete=complete,
                ram=ram, revision=revision, code_bytes=code_bytes, mode_command=command, profile=profile,
                selectors_before=pre, selectors_after=post,
                opening=dict(zip(STATES, words[46:64], strict=True)),
                closing=dict(zip(STATES, words[64:], strict=True)), errors=errors, rows=rows,
                **summarize(rows, arms))


def decode_order(raw):
    visits = 4
    rows_per_issuer = visits * len(ORDER_ARMS)
    expected_count = len(ORDER_BANKS) * len(ISSUERS) * rows_per_issuer
    if len(raw) != ORDER_HEADER.size + expected_count * ORDER_ROW.size:
        raise ValueError("Invalid SMO1 packet size")
    h = ORDER_HEADER.unpack_from(raw)
    _, version, flags, count, complete, profile, rounds, code_bytes = h[:8]
    if (version, count, profile, rounds, code_bytes) != (1, expected_count, 10, 64, 0x100) or complete > count:
        raise ValueError("Invalid SMO1 packet header")
    rows, errors, cohorts = [], [], {}
    for i, w in enumerate(ORDER_ROW.iter_unpack(raw[ORDER_HEADER.size:])):
        sequence, faults, entry, read, write, center = w[:6]
        if not sequence:
            continue
        cohort, arm = divmod(i, len(ORDER_ARMS))
        issuer_bank, visit = divmod(cohort, visits)
        bank, issuer = divmod(issuer_bank, len(ISSUERS))
        local = 0xa4000100 + bank * 0x1000
        expected = (0xa4000a00 if not issuer else 0x801aa000, local + 44, local + 48, local + 60)
        expected_sequence = cohort * len(ORDER_ARMS) + (len(ORDER_ARMS) - arm if visit & 1 else arm + 1)
        expected_lead = 384 if visit < 2 else 1792
        lead, lo, hi, bank_word = w[54:58]
        if (entry, read, write, center) != expected or sequence != expected_sequence or lead != expected_lead:
            errors.append(f"row {i}: sequence, opening or addresses")
        opened, closed, ordered, loaded = w[8:12]
        row = dict(bank=ORDER_BANKS[bank], issuer=ISSUERS[issuer], visit=visit, arm=ORDER_ARMS[arm],
                   rounds=rounds, schedule="interleaved", sequence=sequence, flags=faults, entry=entry,
                   read=read, write=write, center=center, outer=w[6:8], open=opened, close=closed,
                   ordered=ordered, loaded=loaded, elapsed=elapsed(closed, opened),
                   tail=elapsed(ordered, closed), through_sync=elapsed(ordered, opened),
                   source=w[12], stack_output=w[13], sink=w[14], store_sink=w[15], guard=w[16],
                   center_sink=w[17], before=dict(zip(STATES, w[18:36], strict=True)),
                   after=dict(zip(STATES, w[36:54], strict=True)), lead=lead, bank_edge=(lo, hi, bank_word),
                   after_edge=elapsed(opened, hi))
        rows.append(row)
        cohorts.setdefault((row["bank"], row["issuer"], visit), {})[row["arm"]] = row
    contrasts = []
    for (bank, issuer, visit), arms in cohorts.items():
        if arms.keys() != set(ORDER_ARMS):
            continue
        contrast = dict(bank=bank, issuer=issuer, visit=visit, lead=arms["sham"]["lead"])
        for metric in ("elapsed", "through_sync"):
            sham, store, load, both = (arms[a][metric] for a in ORDER_ARMS)
            contrast[metric] = dict(store_minus_sham=store - sham, load_minus_sham=load - sham,
                                    pair_minus_sham=both - sham, interaction=both + sham - store - load)
        contrasts.append(contrast)
    if complete == count and len(rows) != count:
        errors.append("Missing SMO1 arms")
    return dict(sha256=sha256(raw).hexdigest(), flags=flags, count=count, complete=complete,
                profile=profile, rounds=rounds, code_bytes=code_bytes,
                mi_mask=h[8:10], opening=dict(zip(STATES, h[10:28], strict=True)),
                closing=dict(zip(STATES, h[28:46], strict=True)),
                rows=rows, contrasts=contrasts, errors=errors)


def compare(current, reference):
    fields = ("visit", "issuer", "rounds", "schedule", "arm")
    if current.get("profile") == 10 or reference.get("profile") == 10:
        fields = ("bank", *fields)
    previous = {tuple(r.get(f) for f in fields): r for r in reference["rows"]}
    rows = []
    for row in current["rows"]:
        key = tuple(row.get(f) for f in fields)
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
    return bool(args.check and (report["flags"] or report["errors"] or report["complete"] != report["count"]))


if __name__ == "__main__":
    raise SystemExit(main())
