#!/usr/bin/env python3
"""Export CIR1 visits and store-minus-sham intervals in CPU clocks."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode

HEADER = struct.Struct(">4s82I")
ROW = struct.Struct(">49I")
TRAIN_ROW = struct.Struct(">55I")
GROUPS = (
    "dmem-last", "dmem-train", "imem-last", "imem-train",
    "kseg1-last", "kseg1-train", "cached-last", "cached-train",
    "cached-next-cold", "cached-first", "cached-current-cold",
    "invalidate-warm", "invalidate-next-cold",
    "dmem-kseg1-operand", "cached-kseg1-operand", "dmem-post", "imem-post",
    "dmem-spaced", "cached-spaced", "dmem-mixed",
)
SPACING = (
    "kseg1-pc1c", "kseg1-pc20", "kseg1-pc24", "kseg1-pc28", "kseg1-pair-adjacent", "kseg1-pair-spaced",
    "dmem-pc1c", "dmem-pc20", "dmem-pc24", "dmem-pc28", "dmem-pair-adjacent", "dmem-pair-spaced",
    "cached-pc1c", "cached-pc20", "cached-pc24", "cached-pc28", "cached-pair-adjacent", "cached-pair-spaced",
    "dmem-post-free", "dmem-post-0", "dmem-post-1", "dmem-post-2", "dmem-post-4",
    "imem-post-free", "imem-post-0", "imem-post-1", "imem-post-2", "imem-post-4",
    "kseg1-row-same", "kseg1-row-cross",
)
TRAIN_PATTERNS = tuple(f"consecutive-{n}" for n in range(1, 8)) + (
    "split-2-1", "split-2-2", "split-3-3", "mixed-2-i-2",
)
TRAINS = tuple(f"{issuer}-train-{pattern}" for issuer in ("dmem", "cached") for pattern in TRAIN_PATTERNS)
PORT_PATTERNS = tuple(f"{'d' * length}-{shift}" for length in (2, 3, 4) for shift in range(4)) + (
    "split-0", "split-2", "same-index", "alternating-index",
)
PORTS = tuple(f"{issuer}-port-{pattern}" for issuer in ("dmem", "imem", "kseg1", "cached") for pattern in PORT_PATTERNS)
PREDECESSORS = tuple(f"{issuer}-fixed-{sink}-{gap}"
                     for issuer in ("dmem", "imem", "cached") for gap in (0, 1, 2, 4)
                     for sink in ("none", "ram", "mask", "hit"))
BUS = (
    "control", "h_start", "v_start", "current", "sp_status", "sp_full", "sp_busy",
    "ai_status", "ai_len", "dp_status", "pi_status", "si_status", "ri",
)
BAD_TIMING = 32


def inner_span(row):
    start, stop = row["inner"]
    return (stop - start) & 0xffffffff


def valid_timing(row):
    return row["clocks"] != 0 and not (row["flags"] & ~BAD_TIMING)


def capture(path):
    raw = path.read_bytes()
    mailbox = None
    if raw[:4] != b"CIR1":
        mailbox, raw = decode(raw)
        if mailbox["id"] not in (4074, 4075, 4076, 4077):
            raise ValueError("expected a CIR1 mailbox (#4074–#4077)")
    head = HEADER.unpack_from(raw)
    wire = TRAIN_ROW if head[1] in (3, 4, 5) else ROW
    if (head[0] != b"CIR1" or head[1] not in (1, 2, 3, 4, 5) or head[2] != wire.size
            or len(raw) != HEADER.size + head[3] * wire.size):
        raise ValueError("invalid CIR1 header or size")
    groups = (GROUPS, GROUPS + SPACING, GROUPS + SPACING + TRAINS, GROUPS + SPACING + TRAINS + PORTS,
              GROUPS + SPACING + TRAINS + PORTS + PREDECESSORS)[head[1] - 1]
    rows = []
    pairs = {}
    for row in wire.iter_unpack(raw[HEADER.size:]):
        group, data, active, flags, clocks = row[23:28]
        if group >= len(groups) or data > 1 or active > 1 or row[1] >= 6:
            raise ValueError("invalid CIR1 group, cache, arm or phase")
        key = (groups[group], "D" if data else "I", row[1])
        sample = dict(
            group=key[0], cache=key[1], phase=key[2], active=bool(active),
            flags=flags, clocks=clocks, origin=row[0], entry=f"{row[2]:08x}",
            index=f"{row[3]:08x}", cold=bool(row[4] & 1), bank=row[5:7],
            found=bool(row[7]), timed=row[8:14], inner=row[14:16],
            code_before=row[16:19], code_after=row[19:22], marker=row[22],
            before=row[28:34], after=row[34:40], stored=row[40:43],
            mixed_before=row[43:46], mixed_after=row[46:49],
        )
        if row[4] & 2:
            sample["row_anchor"] = row[17]
        if groups[group] in PREDECESSORS:
            _, _, sink, gap = groups[group].split("-")
            sample.update(sink=sink, gap=int(gap), store_address=f"{row[43]:08x}", store_word=row[44],
                          mask=(row[45], row[48]), mi_pending=(row[50], row[53]), mi_mode=(row[51], row[54]),
                          sink_tags=(row[49], row[52]), cached_word=row[46], drained_word=row[47])
        elif group >= len(GROUPS) + len(SPACING):
            sample["before"] += row[49:52]
            sample["after"] += row[52:55]
        rows.append(sample)
        arms = pairs.setdefault(key, {})
        if active in arms:
            raise ValueError(f"CIR1 cell repeated: {key}, active={active}")
        arms[active] = sample
    contrasts = []
    for (group, cache, phase), arms in sorted(pairs.items()):
        if set(arms) != {0, 1}:
            raise ValueError(f"CIR1 cell missing its pair: {group}, {cache}, {phase}")
        sham, active = arms[0], arms[1]
        # A failed exact timing score still supplies the measured interval.
        valid = valid_timing(sham) and valid_timing(active)
        contrasts.append(dict(
            group=group, cache=cache, phase=phase, sham=sham["clocks"], active=active["clocks"],
            excess=active["clocks"] - sham["clocks"] if valid else None,
            inner_count_excess=inner_span(active) - inner_span(sham) if valid else None,
        ))
    predecessor_contrasts = []
    for pair in contrasts:
        if pair["group"] in PREDECESSORS:
            issuer, _, sink, gap = pair["group"].split("-")
            sham = pairs[pair["group"], pair["cache"], pair["phase"]][False]
            control = pairs.get((f"{issuer}-fixed-none-{gap}", pair["cache"], pair["phase"]))
            if control:
                baseline = control[False]
                delta = sham["clocks"] - baseline["clocks"] if valid_timing(sham) and valid_timing(baseline) else None
                predecessor_contrasts.append(dict(**pair, issuer=issuer, sink=sink, gap=int(gap),
                                                  store_minus_no_store=delta))
    packet = dict(path=str(path), mailbox=mailbox, flags=head[4], selector=head[5],
                  runner=f"{head[6]:08x}", saved_tag=head[7:9],
                  bus_before=dict(zip(BUS, head[9:22], strict=True)),
                  bus_after=dict(zip(BUS, head[22:35], strict=True)),
                  contrasts=contrasts, rows=rows)
    if head[1] == 5:
        packet["predecessor_contrasts"] = predecessor_contrasts
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    args = parser.parse_args()
    print(json.dumps([capture(path) for path in args.captures], indent=2))


if __name__ == "__main__":
    main()
