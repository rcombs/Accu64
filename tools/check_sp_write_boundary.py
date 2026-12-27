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
REARM_PROFILES = (0x17, 0x18)
STRIDE_PROFILES = (0x19, 0x1A)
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
REARM_HEIGHT = 128
REARM_SCOUT_GEOMETRIES = (
    *((base + offset, 2048, 28000) for offset in (0, 8, 16, 24, 32, 48, 64, 96, 112, 120)
      for base in (0, 128)),
    (0x408, 2048, 28000),
    *((offset, 1024, 13000) for offset in (0, 8, 0x408)),
    *((0, width, 1024) for width in (120, 128, 136)),
)
REARM_GEOMETRIES = REARM_SCOUT_GEOMETRIES + tuple(
    (base + offset, 2048, 28000) for offset in (72, 80, 88) for base in (0, 128))
REARM_TIGHT = (0, 1, 2, 3, 4, 5, 18, 19, 20)
STRIDES = (256, 1024, 2048)
STRIDE_WIDTHS = (120, 128, 136, 152, 168, 192, 200)
STRIDE_PLAN = tuple((pitch, width, queued) for queued, widths in ((False, STRIDE_WIDTHS), (True, (128, 136)))
                    for pitch in STRIDES for width in widths)
STRIDE_COUNT = len(STRIDE_PLAN) * PHASES
# Six late width deltas and one queued delta, each with three stride pairs.
STRIDE_CONTRASTS = len(STRIDE_WIDTHS) * len(STRIDES) * PHASES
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

REARM_COMPARISONS = (
    *((f"2048-offset-{REARM_GEOMETRIES[i][0]:03x}-minus-{REARM_GEOMETRIES[i - 1][0]:03x}", i, i - 1)
      for i in range(1, 20, 2)),
    *((f"2048-offset-{REARM_GEOMETRIES[i][0]:03x}-minus-{REARM_GEOMETRIES[i - 2][0]:03x}", i, i - 2)
      for i in range(2, 20)),
    ("2048-holdout-408-minus-088", 20, 3),
    ("1024-contained-008-minus-000", 22, 21),
    ("1024-seam-408-minus-contained-008", 23, 22),
    ("contained-width-128-minus-120", 25, 24),
    ("contained-width-136-minus-128", 26, 25),
)
REARM_EXTRA_COMPARISONS = (
    *((f"2048-offset-{REARM_GEOMETRIES[i][0]:03x}-minus-{REARM_GEOMETRIES[i - 1][0]:03x}", i, i - 1)
      for i in (28, 30, 32)),
    *((f"2048-offset-{REARM_GEOMETRIES[a][0]:03x}-minus-{REARM_GEOMETRIES[b][0]:03x}", a, b)
      for a, b in ((27, 12), (29, 27), (31, 29), (14, 31), (28, 13), (30, 28), (32, 30), (15, 32))),
)


def rearm_plan(version):
    geometries = REARM_SCOUT_GEOMETRIES if version == 2 else REARM_GEOMETRIES
    return geometries, (len(geometries) + len(REARM_TIGHT)) * PHASES


def packetize(offset, width):
    """Describe the proposed 128-byte cap with a forced split at the page seam."""
    first = min(width, 2048 - offset)
    second = width - first
    sizes = []
    for span in (first, second):
        full, tail = divmod(span, 128)
        sizes.extend([128] * full)
        if tail:
            sizes.append(tail)
    return dict(pages=[first, second] if second else [first], packets=len(sizes), tail=sizes[-1],
                new_page_starts_with_row_tail=0 < second <= 128)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2536, "RWB1"):
            raise ValueError("Expected a completed #2536 RWB1 mailbox")
    if len(data) < 8:
        raise ValueError("Truncated RWB1 header")
    version = int.from_bytes(data[4:8], "big")
    rearm = version in (2, 3)
    stride_sweep = version == 4
    if stride_sweep:
        header, profiles, total = Struct(f">4s{10 + len(STRIDE_PLAN)}I"), STRIDE_PROFILES, STRIDE_COUNT
    elif rearm:
        geometries, total = rearm_plan(version)
        header, profiles = Struct(f">4s{10 + total // PHASES}I"), REARM_PROFILES
    else:
        header, profiles, total = HEADER, PROFILES, COUNT
    if len(data) < header.size:
        raise ValueError("Truncated RWB1 header")
    magic, version, profile, stride, count, flags, duration, primer_address, *state = header.unpack_from(data)
    origins, video = state[:-3], state[-3:]
    if (magic != b"RWB1" or version not in (1, 2, 3, 4) or profile not in profiles or stride != ROW.size
            or count > total or len(data) != header.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Incorrect RWB1 layout or selector")

    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[header.size:])):
        cell, schedule, errors, digest, dest, command, advance, dwell, delay, count_offers, phase, primer_word = w[:12]
        if cell >= total:
            raise ValueError("RWB1 cell outside plan")
        if stride_sweep:
            group, requested = divmod(cell, PHASES)
            pitch, width, queued = STRIDE_PLAN[group]
            geometry, offset, skip, local, height, quiet_delay = group, 0, pitch - width, 0x1000, REARM_HEIGHT, 1024
        elif rearm:
            group, requested = divmod(cell, PHASES)
            queued = group >= len(geometries)
            geometry = REARM_TIGHT[group - len(geometries)] if queued else group
            offset, width, quiet_delay = geometries[geometry]
            skip, local, height = 2048 - width, 0x1000, REARM_HEIGHT
        else:
            geometry, observer_phase = divmod(cell, 2 * PHASES)
            observer, requested = divmod(observer_phase, PHASES)
            offset, width, skip, local = GEOMETRIES[geometry]
            height, group, queued, quiet_delay = SIZE // width, geometry, observer == 0, 28000
        spans = list(zip(w[12:38:2], w[13:38:2], strict=True))
        bank, opening, primer, offer0, offer1, offer2, first_poll, *polls = spans
        last_full0, last_full1, free_full0, free_full1, last_busy, free_busy = polls
        retire0 = span_event(last_full0, free_full0)
        retire1 = span_event(last_full1, free_full1)
        idle = span_event(last_busy, free_busy)
        half = delta(*opening)
        stamp = w[42]
        relative = delta(origins[group], stamp)
        realized = 2 * (relative % 3) + half - 1
        bank_age = elapsed(bank, offer0)
        timing = dict(first_service=elapsed(offer0, retire0 if queued else idle),
                      middle_service=elapsed(retire0, retire1), final_service=elapsed(retire1, idle),
                      total_service=elapsed(offer0, idle))
        plan_ok = (cell == (total - 1 - i if profile == profiles[1] else i) and requested == phase
                   and schedule == (0 if queued else 4) and dest == BASE + offset
                   and command == (skip << 20 | (height - 1) << 12 | (width - 1))
                   and advance == height * (width + skip) and count_offers == (3 if queued else 1)
                   and dwell == 0 and delay == (0 if queued else quiet_delay))
        phase_ok = (half in (1, 2) and delta(opening[0], stamp) == 4 and phase == realized
                    and relative < 0x80000000 and 0 < delta(*bank) <= 128 and 190 <= bank_age[0] <= 330)
        rows.append(dict(
            cell=cell, geometry=geometry, group=group, schedule="tight-queue" if queued else "late-poll",
            flags=errors, signature=digest, destination=dest, offset=offset, width=width, rows=height,
            skip=skip, bytes=height * width, source=local, source_wraps=(height * width) // 4096,
            command=command, advance=advance, delay=delay,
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
        if rearm or stride_sweep:
            rows[-1]["packing_model"] = packetize(offset, width)
        if stride_sweep:
            rows[-1]["row_stride"] = pitch
            rows[-1]["page_turns"] = (height - 1) * pitch // 2048

    return dict(version=version, profile=profile, count=count, flags=flags, duration=duration, origins=origins,
                vi=video, primer_address=primer_address, mailbox=mailbox, rows=rows)


def passed(packet):
    total = expected_count(packet["version"])
    return (packet["count"] == total and not packet["flags"] and packet["primer_address"] == BASE
            and packet["vi"] == [0, 0, 0x03FF0000]
            and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"]))
            and all(row["plan_ok"] and row["phase_ok"] and row["done"] and not row["flags"]
                    and row["mem_addr"] == (row["source"] | (row["bytes"] % 4096))
                    and row["dram_addr"] == row["offer_destinations"][-1] + row["advance"] - row["skip"]
                    for row in packet["rows"]))


def expected_count(version):
    if version == 4:
        return STRIDE_COUNT
    return rearm_plan(version)[1] if version in (2, 3) else COUNT


def signed_difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def stride_contrasts(packet):
    # Timing-failure flags still leave valid raw intervals for diagnosis.
    rows = {(r["schedule"], r["row_stride"], r["width"], r["phase"]): r
            for r in packet["rows"] if not r["flags"] & ~32 and r["plan_ok"] and r["phase_ok"]}

    def matched(keys):
        points = [rows.get(key) for key in keys]
        if (any(p is None for p in points)
                or max(p["bank_age"][0] for p in points) > min(p["bank_age"][1] for p in points)):
            return None
        return points

    results = []
    for schedule, widths in (("late-poll", STRIDE_WIDTHS), ("tight-queue", (136,))):
        for phase in range(PHASES):
            for width in widths:
                if width == 128:
                    continue
                keys = {pitch: [(schedule, pitch, w, phase) for w in (width, 128)] for pitch in STRIDES}
                for i, pitch in enumerate(STRIDES):
                    arms = matched(keys[pitch])
                    if arms is not None:
                        high, low = arms
                        bands = {k: signed_difference(a, low["timing"][k]) for k, a in high["timing"].items()
                                 if a is not None and low["timing"][k] is not None}
                        results.append(dict(kind="width", schedule=schedule, phase=phase, width=width,
                                            stride=pitch, cells=[r["cell"] for r in arms], bands=bands))
                    for baseline in STRIDES[:i]:
                        points = matched(keys[pitch] + keys[baseline])
                        if points is None:
                            continue
                        high, full, earlier, earlier_full = points
                        bands = {
                            k: signed_difference(signed_difference(a, full["timing"][k]),
                                                 signed_difference(earlier["timing"][k], earlier_full["timing"][k]))
                            for k, a in high["timing"].items()
                            if all(r["timing"][k] is not None for r in points)
                        }
                        turns = high["page_turns"] - earlier["page_turns"]
                        results.append(dict(kind="interaction", schedule=schedule, phase=phase, width=width,
                                            stride=pitch, compared_to=baseline, extra_page_turns=turns,
                                            cells=[r["cell"] for r in points], bands=bands,
                                            first_rcp_clocks_per_extra_turn=[4 * t / (3 * turns)
                                                                            for t in bands["first_service"]]))
    return results


def contrasts(packet):
    if packet["version"] == 4:
        return stride_contrasts(packet)
    rearm = packet["version"] >= 2
    by_cell = {(r["geometry"], r["schedule"], r["phase"]): r for r in packet["rows"] if not r["flags"]}
    results = []
    comparisons = REARM_COMPARISONS if rearm else COMPARISONS
    if packet["version"] == 3:
        comparisons += REARM_EXTRA_COMPARISONS
    for name, high, low in comparisons:
        for schedule in ("tight-queue", "late-poll"):
            for phase in range(PHASES):
                a, b = (by_cell.get((g, schedule, phase)) for g in (high, low))
                if a is None or b is None or max(a["bank_age"][0], b["bank_age"][0]) > min(
                        a["bank_age"][1], b["bank_age"][1]):
                    continue
                bands = {field: [span[0] - b["timing"][field][1], span[1] - b["timing"][field][0]]
                         for field, span in a["timing"].items() if span and b["timing"][field]}
                record = dict(name=name, phase=phase, schedule=schedule, cells=[a["cell"], b["cell"]], bands=bands)
                if rearm:
                    record["first_master_ticks_per_row"] = [4 * t / REARM_HEIGHT for t in bands["first_service"]]
                    record["first_rcp_clocks_per_row"] = [t / 3 for t in record["first_master_ticks_per_row"]]
                results.append(record)
    if rearm:
        for phase in range(PHASES):
            rows = [by_cell.get((g, "late-poll", phase)) for g in (24, 25, 26)]
            if (any(r is None for r in rows)
                    or max(r["bank_age"][0] for r in rows) > min(r["bank_age"][1] for r in rows)):
                continue
            short, full, extra = [r["timing"]["first_service"] for r in rows]
            band = [extra[0] - 2 * full[1] + short[0], extra[1] - 2 * full[0] + short[1]]
            master = [4 * t / REARM_HEIGHT for t in band]
            results.append(dict(name="contained-extra-packet-one-beat-difference", phase=phase,
                                schedule="late-poll", cells=[r["cell"] for r in rows],
                                bands={"first_service": band}, first_master_ticks_per_row=master,
                                first_rcp_clocks_per_row=[t / 3 for t in master]))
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
                    total = expected_count(packet["version"])
                    raise ValueError(f"RWB1 selector {packet['profile']:#04x} failed with flags "
                                     f"{packet['flags']:#04x}, {packet['count']}/{total} visits, {bad}")
                if packet["version"] == 4:
                    comparisons = stride_contrasts(packet)
                    if any(sum(c["kind"] == kind for c in comparisons) != STRIDE_CONTRASTS
                           for kind in ("width", "interaction")):
                        raise ValueError("Missing same-phase RWB1 stride contrast")
        if args.reciprocal:
            profiles = {2: REARM_PROFILES, 3: REARM_PROFILES, 4: STRIDE_PROFILES}.get(packets[0]["version"], PROFILES)
            if (len(packets) != 2 or {p["profile"] for p in packets} != set(profiles)
                    or len({p["version"] for p in packets}) != 1):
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
