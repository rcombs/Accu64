#!/usr/bin/env python3
"""Decode MWR1 successor-return clocks and the matched clean and sham controls."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import count_delta
from scope_mailbox import decode as decode_mailbox


TARGETS = ("MI_VERSION", "VI_WIDTH", "SP_STATUS", "DPC_STATUS", "RI_REFRESH", "SP_DMEM", "RDRAM", "register")
HISTORIES = ("same-page", "displaced", "final-line-only")
ARMS = ("sham", "clean", "dirty", "clean-reference", "dirty-reference")
SLOTS = (0, 2, 4, 8, 12, 24)
HEADER = Struct(">53I")
ROW = Struct(">30I")
FIELDS = ("arm lead phase flags edge_lo edge_hi edge_ri prior_ri final_ri gate "
          "open0 open1 open2 issue0 issue1 issue2 read close0 close1 close2 value backing witness_close "
          "early_pre early_post last_pre last_post backing_errors issue_clocks service_clocks").split()
BUS_FIELDS = "control h_start v_start h_sync v_sync leap ri busy".split()


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2680 or mailbox["status"]:
            raise ValueError("expected a completed #2680 MWR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated MWR1 header")
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, cache_pc, read_pc,
     data, peer, *extra) = HEADER.unpack_from(raw)
    if (magic, stride) != (0x4d575231, ROW.size) or version not in (1, 2) or profile not in (10, 11):
        raise ValueError("unexpected MWR1 format")
    phases = (0, 3) if version == 1 else (0, 2, 4)
    cells = list(product(phases, HISTORIES, TARGETS, SLOTS))
    if (expected != len(cells) * len(ARMS) or count > expected or len(raw) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect MWR1 schedule size")
    reverse = profile == 11
    if reverse:
        cells.reverse()
    order = (0, 2, 4, 1, 3) if reverse else (0, 1, 3, 2, 4)
    samples = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(FIELDS, words, strict=True))
        phase, history, target, slots = cells[i // len(ARMS)]
        if row["arm"] != order[i % len(ARMS)]:
            raise ValueError(f"unexpected MWR1 arm at row {i}")
        row.update(index=i, arm=ARMS[row["arm"]], target=target, history=history, slots=slots, start_phase=phase)
        row["read_age"] = [count_delta(row["read"], row[k]) for k in ("edge_hi", "edge_lo")]
        issue_half = count_delta(row["issue1"], row["issue0"])
        row["read_half"] = (issue_half + slots + 5) % 2
        row["read_phase"] = 2 * (count_delta(row["read"], origin) % 3) + row["read_half"]
        row["pre_read_clocks"] = row["issue_clocks"] + slots + 5
        row["total_clocks"] = row["pre_read_clocks"] + row["service_clocks"]
        samples.append(row)
    state = {}
    for index, name in enumerate(("saved", "before", "after", "restored"), 1):
        state[name] = dict(zip(BUS_FIELDS, extra[8 * index:8 * (index + 1)], strict=True))
    return dict(magic="MWR1", version=version, profile=profile, count=count, expected=expected, flags=flags, elapsed=elapsed,
                origin=origin, cache_pc=cache_pc, read_pc=read_pc, data=data, peer=peer, mailbox=mailbox,
                expected_word=dict(zip(TARGETS, extra[:8], strict=True)), state=state, samples=samples)


def contrasts(p):
    samples = p["samples"]
    for i in range(0, len(samples), len(ARMS)):
        group = samples[i:i + len(ARMS)]
        if len(group) < len(ARMS) or any(r["flags"] for r in group):
            continue
        rows = {r["arm"]: r for r in group}
        c, d = rows["clean"], rows["dirty"]
        cr, dr = rows["clean-reference"], rows["dirty-reference"]
        matched = all(r["read_phase"] == ref["read_phase"] and r["edge_ri"] == ref["edge_ri"]
                      and abs(r["read_age"][0] - ref["read_age"][0]) <= 5
                      and max(r["read_age"][0], ref["read_age"][0]) <= min(r["read_age"][1], ref["read_age"][1])
                      for r, ref in ((c, cr), (d, dr)))
        clean_residual = c["service_clocks"] - cr["service_clocks"]
        dirty_residual = d["service_clocks"] - dr["service_clocks"]
        yield dict(start_phase=d["start_phase"], target=d["target"], history=d["history"], slots=d["slots"],
                   rows=[r["index"] for r in group], matched=matched,
                   issue=d["issue_clocks"] - c["issue_clocks"], service=d["service_clocks"] - c["service_clocks"],
                   total=d["total_clocks"] - c["total_clocks"], clean_residual=clean_residual,
                   dirty_residual=dirty_residual, phase_adjusted_service=dirty_residual - clean_residual)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    p["contrasts"] = list(contrasts(p))
    if args.json:
        print(json.dumps(p, indent=2))
    else:
        print(f"MWR1 #{p['profile']:x}: {p['count']}/{p['expected']} rows flags {p['flags']:#x}, "
              f"CACHE {p['cache_pc']:#x}, LW {p['read_pc']:#x}")
        print("phase target history slots matched issue service total clean-sham dirty-sham adjusted")
        for row in p["contrasts"]:
            print(*(row[k] for k in ("start_phase", "target", "history", "slots", "matched", "issue", "service",
                                     "total", "clean_residual", "dirty_residual", "phase_adjusted_service")))
    if args.check and (p["flags"] or p["count"] != p["expected"] or not passing_result(p["mailbox"])
                       or any(r["flags"] for r in p["samples"]) or not all(r["matched"] for r in p["contrasts"])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
