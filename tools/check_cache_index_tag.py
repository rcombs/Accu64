#!/usr/bin/env python3
"""Decode CST1 indexed tag and invalidate timing by CPU issuer."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4s8I")
BUS = struct.Struct(">13I")
SAMPLE = struct.Struct(">272I")
TRAIN_HEADER = struct.Struct(">4s19I")
TRAIN_SAMPLE = struct.Struct(">290I")
TRAIN_ROWS = 96
BUS_FIELDS = ("control", "h_start", "v_start", "current", "sp_status", "sp_full", "sp_busy",
              "ai_status", "ai_len", "dp_status", "pi_status", "si_status", "ri")
ISSUERS = ("dmem", "cached")
OPS = ("sham", "store", "invalidate")
LENGTHS = (1, 32, 128)
VISITS = 2
ARMS = VISITS * len(ISSUERS) * 2 * len(LENGTHS) * len(OPS)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] or mailbox["raw_magic"] != "CST1":
            raise ValueError("expected a CST1 scope mailbox")
    if raw.startswith(b"CST1\x00\x00\x00\x02"):
        return decode_train(raw, mailbox)
    offset = HEADER.size + 2 * BUS.size
    if len(raw) != offset + ARMS * SAMPLE.size:
        raise ValueError("invalid CST1 packet size")
    magic, version, stride, complete, flags, cached, dmem, saved_lo, saved_hi = HEADER.unpack_from(raw)
    if magic != b"CST1" or version not in (1, 3) or stride != SAMPLE.size or complete > ARMS:
        raise ValueError("invalid CST1 header")
    samples = iter(SAMPLE.iter_unpack(raw[offset:]))
    pairs = []
    for visit in range(VISITS):
        for issuer in ISSUERS:
            for cache in ("i", "d"):
                for length in LENGTHS:
                    observations = {}
                    for op in OPS:
                        s = next(samples)
                        sample = dict(
                            entry=s[0], opcode_pc=s[0] + 4, first=s[1], last=s[2], stride=s[3],
                            count=[s[4], s[5]], elapsed=(s[5] - s[4]) & 0xffffffff,
                            cursor=s[6], flags=s[7],
                            before=s[12:14 + length], after=s[142:144 + length],
                        )
                        if version == 3 and issuer == "dmem":
                            sample.update(origin=s[8], launch_clocks=s[9], launch_phase=s[9] % 6,
                                          bank=s[10:12], bank_open_age=elapsed(s[11], s[4]),
                                          bank_close_age=elapsed(s[10], s[5]))
                        else:
                            sample.update(code_before=s[8:10], code_after=s[10:12])
                        observations[op] = sample
                    sham = observations["sham"]["elapsed"]
                    deltas = {op: observations[op]["elapsed"] - sham for op in OPS[1:]}
                    pairs.append(dict(visit=visit, issuer=issuer, cache=cache, lines=length,
                                      observations=observations, deltas=deltas,
                                      delta_bounds={op: [x - 1, x + 1] for op, x in deltas.items()}))
    slopes = []
    for i in range(0, len(pairs), len(LENGTHS)):
        short, long = pairs[i + 1:i + 3]
        deltas = {op: long["deltas"][op] - short["deltas"][op] for op in OPS[1:]}
        slopes.append(dict(
            visit=short["visit"], issuer=short["issuer"], cache=short["cache"],
            added_lines=long["lines"] - short["lines"],
            delta_count=deltas,
            delta_count_bounds={op: [count - 2, count + 2] for op, count in deltas.items()},
        ))
    before, after = (dict(zip(BUS_FIELDS, BUS.unpack_from(raw, i), strict=True))
                     for i in (HEADER.size, HEADER.size + BUS.size))
    return dict(scope="CST1", version=version, mailbox=mailbox, complete=complete, flags=flags, cached=cached, dmem=dmem,
                saved_tag=[saved_lo, saved_hi], before=before, after=after, pairs=pairs, slopes=slopes)


def elapsed(start, stop):
    return (stop - start) & 0xffffffff


def tap_half(tap, opening=False):
    first = elapsed(tap[0], tap[1])
    return first - 1 if first in (1, 2) and elapsed(tap[0], tap[2]) == (4 if opening else 3) else None


def train_intervals(row):
    setup_half = tap_half(row["setup"], opening=True)
    launch_half = tap_half(row["launch"])
    return_half = tap_half(row["returned"])
    setup = call = None
    if setup_half is not None and launch_half is not None:
        setup = 2 * elapsed(row["setup"][2], row["launch"][0]) + launch_half - setup_half
    if return_half is not None and launch_half is not None:
        call = 2 * elapsed(row["launch"][2], row["returned"][0]) + return_half - launch_half
    body_count = elapsed(row["open"][2], row["close"][0])
    row["setup_clocks"] = setup
    row["call_clocks"] = call
    row["body_count"] = body_count
    row["body_clocks"] = [2 * body_count - 1, 2 * body_count + 1]
    entry = 2 * elapsed(row["launch"][2], row["open"][0])
    row["entry_clocks"] = [entry - launch_half, entry + 1 - launch_half] if launch_half is not None else None
    exit_time = 2 * elapsed(row["close"][2], row["returned"][0])
    row["exit_clocks"] = [exit_time + return_half - 1, exit_time + return_half] if return_half is not None else None
    row["bank_launch_age"] = [elapsed(edge, row["setup"][2]) for edge in reversed(row["edge"])]
    opening = 2 * elapsed(row["origin"], row["open"][2])
    row["body_open_phase_candidates"] = [opening % 6, (opening + 1) % 6]
    row["call_launch_phase"] = (2 * elapsed(row["origin"], row["launch"][2]) + launch_half) % 6 \
        if launch_half is not None else None
    row["call_return_phase"] = (2 * elapsed(row["origin"], row["returned"][0]) + return_half) % 6 \
        if return_half is not None else None


def contrast(positive, negative):
    """Apply the same signed comparison to exact cached and bounded SP taps."""
    result = {
        f: sum(r[f] for r in positive) - sum(r[f] for r in negative)
        if all(r[f] is not None for r in (*positive, *negative)) else None
        for f in ("setup_clocks", "call_clocks", "body_count")
    }
    for f in ("entry_clocks", "body_clocks", "exit_clocks"):
        result[f] = [
            sum(r[f][i] for r in positive) - sum(r[f][1 - i] for r in negative)
            for i in (0, 1)
        ] if all(r[f] is not None for r in (*positive, *negative)) else None
    return result


def train_contrasts(rows):
    cells = {(r["lines"], r["cache"], r["pi"], r["op"], r["phase"]): r for r in rows}
    if len(cells) != TRAIN_ROWS:
        return []
    result = []
    for phase in range(6):
        for cache in ("i", "d"):
            by_length = []
            for lines in (32, 128):
                deltas = {}
                for pi in ("idle", "active"):
                    sham, store = (cells[lines, cache, pi, op, phase] for op in ("sham", "store"))
                    deltas[pi] = contrast([store], [sham])
                    deltas[pi]["same_call_return_phase"] = store["call_return_phase"] == sham["call_return_phase"]
                    deltas[pi]["shared_body_open_phases"] = sorted(set(store["body_open_phase_candidates"]) &
                                                                  set(sham["body_open_phase_candidates"]))
                positive = [cells[lines, cache, "active", "store", phase],
                            cells[lines, cache, "idle", "sham", phase]]
                negative = [cells[lines, cache, "active", "sham", phase],
                            cells[lines, cache, "idle", "store", phase]]
                interaction = contrast(positive, negative)
                by_length.append((positive, negative))
                pi_minus_idle = {op: contrast([cells[lines, cache, "active", op, phase]],
                                             [cells[lines, cache, "idle", op, phase]])
                                 for op in ("sham", "store")}
                result.append(dict(cache=cache, phase=phase, lines=lines, store_minus_sham=deltas,
                                   pi_minus_idle=pi_minus_idle, interaction=interaction))
            (short_pos, short_neg), (long_pos, long_neg) = by_length
            result.append(dict(cache=cache, phase=phase, added_lines=96, added_groups=24,
                               long_minus_short_interaction=contrast(long_pos + short_neg, long_neg + short_pos)))
        for lines in (32, 128):
            for pi in ("idle", "active"):
                positive = [cells[lines, "d", pi, "store", phase], cells[lines, "i", pi, "sham", phase]]
                negative = [cells[lines, "d", pi, "sham", phase], cells[lines, "i", pi, "store", phase]]
                result.append(dict(phase=phase, lines=lines, pi=pi, d_minus_i=contrast(positive, negative)))
    return result


def decode_train(raw, mailbox):
    offset = TRAIN_HEADER.size + 2 * BUS.size
    if len(raw) != offset + TRAIN_ROWS * TRAIN_SAMPLE.size:
        raise ValueError("invalid CST1 train packet size")
    _, _, stride, complete, flags, selector, runner, dmem, dram, cart, length, *saved = TRAIN_HEADER.unpack_from(raw)
    if stride != TRAIN_SAMPLE.size or complete > TRAIN_ROWS or selector not in (1, 2):
        raise ValueError("invalid CST1 train header")
    rows = []
    for n, s in enumerate(TRAIN_SAMPLE.iter_unpack(raw[offset:offset + complete * stride])):
        cell = s[25]
        if cell != (n if selector == 1 else TRAIN_ROWS - 1 - n) or s[1] != cell % 6:
            raise ValueError("invalid CST1 train visit order")
        lines = 128 if cell // 48 else 32
        row = dict(cell=cell, lines=lines, cache=("i", "d")[cell // 24 % 2],
                   pi=("idle", "active")[cell // 12 % 2], op=("sham", "store")[cell // 6 % 2],
                   origin=s[0], phase=s[1], first=s[2], end=s[3], step=s[4], edge=s[5:7], edge_found=s[7],
                   setup=s[8:11], launch=s[11:14], open=s[14:17], close=s[17:20], returned=s[20:23],
                   status=s[23], cursor=s[24], flags=s[26], drained=s[27], dram_end=s[28], cart_end=s[29],
                   before=s[30:32 + lines], after=s[160:162 + lines])
        train_intervals(row)
        rows.append(row)
    before, after = (dict(zip(BUS_FIELDS, BUS.unpack_from(raw, i), strict=True))
                     for i in (TRAIN_HEADER.size, TRAIN_HEADER.size + BUS.size))
    return dict(scope="CST1", version=2, complete=complete, flags=flags, mailbox=mailbox, selector=selector,
                wrapper=runner, dmem=dmem, loop=dmem + 32, dram=dram, cart=cart, bytes=length,
                domain=saved[:4], saved_tag=saved[4:6], saved_pi=saved[6:9], before=before, after=after,
                rows=rows, contrasts=train_contrasts(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--summary", action="store_true", help="Show matched intervals and flags in Count")
    args = parser.parse_args()
    results = {str(path): decode(path.read_bytes()) for path in args.packet}
    if not args.summary:
        print(json.dumps(results, indent=2))
        return
    for name, p in results.items():
        if p["version"] == 2:
            print(f"{name}   {p['complete']}/{TRAIN_ROWS} train visits   flags {p['flags']:#x}")
            print("Phase / cache / lines / PI / op   Setup   DMEM call   Body Count   Launch/return phase   PI status   Flags")
            for r in p["rows"]:
                print(f"{r['phase']} {r['cache']} {r['lines']:3} {r['pi']:6} {r['op']:5}  "
                      f"{str(r['setup_clocks']):>5} {str(r['call_clocks']):>11} {r['body_count']:11}  "
                      f"{r['call_launch_phase']}/{r['call_return_phase']}  {r['status']:#x}  {r['flags']:#x}")
            continue
        print(f"{name}   {p['complete']}/{ARMS} visits   flags {p['flags']:#x}")
        print("Visit / issuer / cache / lines   Sham/Store/Invalidate   Store−sham / Invalidate−sham   Flags")
        for entry in p["pairs"]:
            observations = entry["observations"]
            elapsed = "/".join(str(observations[op]["elapsed"]) for op in OPS)
            flags = "/".join(hex(observations[op]["flags"]) for op in OPS)
            print(f"{entry['visit']} {entry['issuer']:6} {entry['cache']} {entry['lines']:3}  "
                  f"{elapsed:17}  {entry['deltas']['store']:+5} {entry['deltas']['invalidate']:+5}   {flags}")


if __name__ == "__main__":
    main()
