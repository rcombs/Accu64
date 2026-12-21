#!/usr/bin/env python3
"""Decode PBP1 and compare phase-matched PI transfer completion brackets."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct, iter_unpack

try:
    from .check_pi_buffer_drain import delta, difference
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_buffer_drain import delta, difference
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">37I")
ROW = Struct(">42I")
LENGTHS = (4096, 32768, 131072)
AGES = (512, 2880)
MODES = ("cause", "status32", "status128")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (2499, "PBP1"):
            raise ValueError("Expected the #2499 PBP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PBP1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if (magic, version, stride) != (0x50425031, 1, ROW.size) or profile not in (0, 1, 2):
        raise ValueError("Unknown PBP1 packet layout")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError("PBP1 mailbox profile mismatch")
    cells = list(product(LENGTHS if profile else LENGTHS[:2], AGES if profile else AGES[:1], range(len(MODES))))
    order = [(v, *cell) for v in range(2 if profile else 1)
             for cell in (reversed(cells) if bool(v) ^ (profile == 2) else cells)]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid PBP1 packet length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, length, age, mode, row_flags = w[:5]
        if (visit, length, age, mode) != order[index]:
            raise ValueError(f"Unexpected PBP1 visit at row {index}")
        issue_lo, issue_hi = w[15:17]
        half = delta(w[14], w[13]) - 1
        phase = (2 * (issue_lo % 3) + half) % 6 if half in (0, 1) and delta(issue_lo, w[13]) == 4 else None
        last_open, first_close = w[20:22]
        status_names = ("start_pi", "start_mi", "end_pi", "end_mi", "end_dram", "end_cart", "ack_pi", "ack_mi")
        rows.append(dict(visit=visit, length=length, age=age, mode=MODES[mode], flags=row_flags,
                         prime=(w[6], *w[10:13]), posted_length=w[5], poll_address=w[8] if mode else None,
                         ri=(w[9], w[38]), edge=w[24:26], issue=(issue_lo, issue_hi), phase=phase,
                         phase_stamps=w[13:16], launch_age=(delta(issue_lo, w[25]), delta(issue_hi, w[24])),
                         last=(last_open, w[19]), first=(w[17], first_close),
                         last_status=w[26] if mode else None, first_value=w[22], poll_count=w[18],
                         final_spacing=delta(w[17], last_open), cause=w[27:30],
                         completion=(delta(last_open, issue_hi), delta(first_close, issue_lo)),
                         mismatches=w[39], guards=w[40], hash=w[41], **dict(zip(status_names, w[30:38]))))
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags,
                elapsed_count=elapsed, profile=profile, source=h[9], dest=h[10], code=h[13], offer=h[14],
                domain=h[18:22], initial=h[22:31], pcs=dict(zip(MODES, h[31:34])),
                reference=dict(zip(LENGTHS, h[34:37])), rows=rows)


def check_source(packet, rom, lengths=None):
    offset = packet["source"] - 0x10000000
    payload = memoryview(rom)[offset:]
    hash_word = 2166136261
    end = 0
    if lengths is None:
        lengths = LENGTHS if packet["profile"] else LENGTHS[:2]
    for length in lengths:
        if len(payload) < length:
            raise ValueError("Truncated ROM payload")
        for word, in iter_unpack(">I", payload[end:length]):
            hash_word = ((hash_word ^ word) * 16777619) & 0xffffffff
        if hash_word != packet["reference"][length]:
            raise ValueError(f"Cartridge reference hash mismatch for {length} bytes")
        end = length


def contrasts(packet):
    base = {(r["visit"], r["length"], r["age"]): r for r in packet["rows"] if r["mode"] == "cause"}
    pairs = []
    for row in packet["rows"]:
        key = (row["visit"], row["length"], row["age"])
        control = base.get(key)
        if row["mode"] == "cause" or control is None or row["flags"] or control["flags"]:
            continue
        lo = max(row["launch_age"][0], control["launch_age"][0])
        hi = min(row["launch_age"][1], control["launch_age"][1])
        matched = (lo <= hi and row["phase"] is not None and row["phase"] == control["phase"]
                   and row["ri"][0] == control["ri"][0])
        count = difference(row["completion"], control["completion"])
        pairs.append(dict(visit=key[0], length=key[1], age=key[2], mode=row["mode"],
                          opening=(lo, hi) if matched else None, count=count,
                          count_per_128=tuple(t * 128 / key[1] for t in count)))
    return pairs


def envelope(bounds):
    return (min(lo for lo, _ in bounds), max(hi for _, hi in bounds)) if bounds else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    rom = args.rom.read_bytes() if args.rom else None
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        if rom is not None:
            check_source(packet, rom)
        pairs = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs)))
            continue
        matched = sum(p["opening"] is not None for p in pairs)
        print(f"{path}: {packet['complete']}/{packet['expected']} flags {packet['flags']:#x}, "
              f"{matched}/{len(pairs)} launch-matched comparisons")
        for length, age in product(LENGTHS, AGES):
            rows = [r for r in packet["rows"] if (r["length"], r["age"]) == (length, age)]
            if not rows:
                continue
            print(f"{length:6} bytes +{age} Count")
            for mode in MODES:
                selected = [r for r in rows if r["mode"] == mode]
                absolute = envelope([r["completion"] for r in selected if not r["flags"]])
                matched_pairs = [p for p in pairs if p["opening"] is not None
                                 and (p["length"], p["age"], p["mode"]) == (length, age, mode)]
                signed = envelope([p["count"] for p in matched_pairs])
                per_buffer = envelope([p["count_per_128"] for p in matched_pairs])
                rate = f", {per_buffer[0]:+.3f}…{per_buffer[1]:+.3f} Count/128 B" if per_buffer else ""
                print(f"  {mode:9} completion {absolute}, signed {signed}, "
                      f"polls {[r['poll_count'] for r in selected]}, flags {[r['flags'] for r in selected]}{rate}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
