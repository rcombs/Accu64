#!/usr/bin/env python3
"""Decode reciprocal #2536 RWB1 write-service boundary captures."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_sp_write_service import BUDGET, PHASES, ROWS, STATE, delta, elapsed, span_event
from scope_mailbox import decode as decode_mailbox

BASE = 0x400000
SIZE = 256 * 1024
PROFILES = (0x15, 0x16)
GEOMETRIES = (
    *((offset, 2048, 0, 0x1000) for offset in (
        0, 8, 0x78, 0x80, 0x88, 0x3F8, 0x400, 0x408, 0x478, 0x7F8)),
    *((offset, 1024, skip, 0x1000) for skip in (0, 1024) for offset in (8, 0x88, 0x408, 0x7F8)),
    *((offset, 4096, 0, 0x1000) for offset in (8, 0x3F8, 0x400, 0x408)),
    (8, 2048, 0, 0), (0x408, 2048, 0, 0),
)
HEADER = Struct(f">4s{10 + len(GEOMETRIES)}I")
ROW = ROWS[3]
COUNT = len(GEOMETRIES) * 2 * PHASES
COMPARISONS = (
    *((f"2048-offset-{GEOMETRIES[i][0]:03x}-minus-008", i, 1) for i in range(10) if i != 1),
    ("2048-aligned-080-minus-000", 3, 0),
    ("2048-080-minus-078", 3, 2),
    ("2048-088-minus-080", 4, 3),
    ("2048-half-page-400-minus-3f8", 6, 5),
    ("2048-half-page-408-minus-400", 7, 6),
    ("1024-alternating-408-minus-008", 12, 10),
    ("1024-fixed-408-minus-008", 16, 14),
    *((f"1024-fixed-minus-alternating-{GEOMETRIES[i][0]:03x}", i + 4, i) for i in range(10, 14)),
    ("4096-408-minus-008", 21, 18),
    ("4096-half-page-400-minus-3f8", 20, 19),
    ("4096-half-page-408-minus-400", 21, 20),
    ("dmem-408-minus-008", 23, 22),
    ("dmem-minus-imem-008", 22, 1),
    ("dmem-minus-imem-408", 23, 7),
)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2536, "RWB1"):
            raise ValueError("Expected a completed #2536 RWB1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RWB1 header")
    magic, version, profile, stride, count, flags, duration, primer_address, *state = HEADER.unpack_from(data)
    origins, video = state[:-3], state[-3:]
    if (magic != b"RWB1" or version != 1 or profile not in PROFILES or stride != ROW.size
            or count > COUNT or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RWB1 layout or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        cell, schedule, errors, digest, dest, command, advance, dwell, delay, count_offers, phase, primer_word = w[:12]
        if cell >= COUNT:
            raise ValueError("RWB1 cell outside plan")
        geometry, observer_phase = divmod(cell, 2 * PHASES)
        observer, requested = divmod(observer_phase, PHASES)
        offset, width, skip, local = GEOMETRIES[geometry]
        height = SIZE // width
        queued = observer == 0
        spans = list(zip(w[12:38:2], w[13:38:2], strict=True))
        bank, opening, primer, offer0, offer1, offer2, first_poll, *polls = spans
        last_full0, last_full1, free_full0, free_full1, last_busy, free_busy = polls
        retire0 = span_event(last_full0, free_full0)
        retire1 = span_event(last_full1, free_full1)
        idle = span_event(last_busy, free_busy)
        half = delta(*opening)
        stamp = w[42]
        relative = delta(origins[geometry], stamp)
        realized = 2 * (relative % 3) + half - 1
        bank_age = elapsed(bank, offer0)
        timing = dict(first_service=elapsed(offer0, retire0 if queued else idle),
                      middle_service=elapsed(retire0, retire1), final_service=elapsed(retire1, idle),
                      total_service=elapsed(offer0, idle))
        plan_ok = (cell == (COUNT - 1 - i if profile == PROFILES[1] else i) and requested == phase
                   and schedule == (0 if queued else 4) and dest == BASE + offset
                   and command == (skip << 20 | (height - 1) << 12 | (width - 1))
                   and advance == height * (width + skip) and count_offers == (3 if queued else 1)
                   and dwell == 0 and delay == (0 if queued else 28000))
        phase_ok = (half in (1, 2) and delta(opening[0], stamp) == 4 and phase == realized
                    and relative < 0x80000000 and 0 < delta(*bank) <= 128 and 190 <= bank_age[0] <= 330)
        rows.append(dict(
            cell=cell, geometry=geometry, schedule="tight-queue" if queued else "late-poll",
            flags=errors, signature=digest, destination=dest, offset=offset, width=width, rows=height,
            skip=skip, bytes=SIZE, source=local, source_wraps=SIZE // 4096, command=command, advance=advance,
            phase=phase, realized=realized, plan_ok=plan_ok, phase_ok=phase_ok,
            bank=bank, bank_age=bank_age, opening=opening, phase_stamp=stamp, primer=primer,
            primer_word=primer_word, offer_destinations=[dest + advance * n for n in range(count_offers)],
            offers=(offer0, offer1, offer2)[:count_offers], first_poll=first_poll,
            full_last=(last_full0, last_full1), full_free=(free_full0, free_full1),
            busy_last=last_busy, busy_free=free_busy, timing=timing,
            polls=[BUDGET - n if n else 0 for n in w[38:41]], done=w[41],
            before=dict(zip(STATE, w[43:51], strict=True)), after=dict(zip(STATE, w[51:59], strict=True)),
            mem_addr=w[59], dram_addr=w[60], bad_address=w[61], bad_value=w[62],
        ))

    return dict(profile=profile, count=count, flags=flags, duration=duration, origins=origins,
                vi=video, primer_address=primer_address, mailbox=mailbox, rows=rows)


def passed(packet):
    return (packet["count"] == COUNT and not packet["flags"] and packet["primer_address"] == BASE
            and packet["vi"] == [0, 0, 0x03FF0000]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(row["plan_ok"] and row["phase_ok"] and row["done"] and not row["flags"]
                    and row["mem_addr"] == row["source"]
                    and row["dram_addr"] == row["offer_destinations"][-1] + row["advance"] - row["skip"]
                    for row in packet["rows"]))


def contrasts(packet):
    by_cell = {r["cell"]: r for r in packet["rows"] if not r["flags"]}
    results = []
    for name, high, low in COMPARISONS:
        for observer in range(2):
            for phase in range(PHASES):
                slot = observer * PHASES + phase
                a, b = (by_cell.get(g * 2 * PHASES + slot) for g in (high, low))
                if a is None or b is None or max(a["bank_age"][0], b["bank_age"][0]) > min(
                        a["bank_age"][1], b["bank_age"][1]):
                    continue
                bands = {field: [span[0] - b["timing"][field][1], span[1] - b["timing"][field][0]]
                         for field, span in a["timing"].items() if span and b["timing"][field]}
                results.append(dict(name=name, phase=phase, schedule=a["schedule"],
                                    cells=[a["cell"], b["cell"]], bands=bands))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(path.read_bytes()) for path in args.packets]
        if args.check:
            for packet in packets:
                if not passed(packet):
                    bad = [(row["cell"], row["flags"]) for row in packet["rows"] if row["flags"]]
                    raise ValueError(f"RWB1 selector {packet['profile']:#04x} failed with flags "
                                     f"{packet['flags']:#04x}, {packet['count']}/{COUNT} visits, {bad}")
        if args.reciprocal:
            if len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILES):
                raise ValueError("Expected two opposite profiles")
            witnesses = [{row["cell"]: (row["signature"], row["mem_addr"], row["dram_addr"])
                          for row in packet["rows"]} for packet in packets]
            if witnesses[0] != witnesses[1]:
                raise ValueError("Reciprocal functional outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, contrasts=[contrasts(p) for p in packets]), indent=2))


if __name__ == "__main__":
    main()
