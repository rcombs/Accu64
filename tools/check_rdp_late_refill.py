#!/usr/bin/env python3
"""Decode #1434 DLR1/DLR2/DLR3 startup-to-refill and CPU writeback brackets."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">22I")
ROW = Struct(">160I")
SINGLE_EXTRA = Struct(">46I")
SINGLE_READ_PC = Struct(">I")
SINGLE_OFFSETS = (0x60, 0x70, 0x80)
SINGLE_QUIET = (850, 2200, 2208, 2216, 2224, 2232, 2240, 2248, 3300)
SINGLE_POLLED = (2208, 2224, 2240)
SINGLE_VISIT = tuple((offset, quiet, gate) for offset in SINGLE_OFFSETS
                     for quiet, gates in ((1, SINGLE_QUIET), (0, SINGLE_POLLED)) for gate in gates)
OBSERVERS = 24
SIG4, SIG5, SIG6, SIG7 = (1 << n for n in range(11, 15))
BROKE, BUSY = 2, 4


def delta(end, start):
    return ((end - start + 0x80000000) & 0xffffffff) - 0x80000000


def age(bracket, origin):
    return [delta(bracket[0], origin[1]), delta(bracket[1], origin[0])]


def contrast(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a is not None and b is not None else None


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def interval(trace, mask, value):
    return next(([t["previous"], t["hi"]] for t in trace if t["status"] & mask == value), None)


def decode_row(words, source):
    cursor = iter(words)

    def take(n):
        return [next(cursor) for _ in range(n)]

    def named(names):
        return dict(zip(names.split(), take(len(names.split())), strict=True))

    row = named("visit gate short_imem quiet failed")
    row["edge"] = take(2)
    row["vi"] = named("control_before beam_before h_start v_start beam_after control_after ri_before ri_after")
    row["settled"] = named("lo hi sp_before sp_after mem dram len start end current dp mi")
    row.update(named("pc mi_after bad_dmem bad_imem bad_rdram"))
    row["copied"] = take(8)
    row["backing"] = take(8)
    cpu = named("due gap observe_after address")
    cpu["release"] = take(2)
    cpu["writebacks"] = [take(2), take(2)]
    cpu.update(named("ordered initial used complete"))
    cpu["backing_before"] = take(2)
    trace = [named("previous lo status hi") for _ in range(OBSERVERS)]
    cpu["trace"] = trace[:cpu["used"]]
    row["cpu"] = cpu
    row["planned"] = delta(cpu["gap"], 0)
    row["line_offset"] = (cpu["address"] & 0x1fffffff) - source if cpu["used"] else None
    if not cpu["used"]:
        return row

    release = cpu["release"]
    trace = cpu["trace"]
    # The two persistent signals bracket the RD_LEN instruction. Either
    # transition can be merged into another transition by the CPU poll.
    before = interval(trace, SIG6, SIG6)
    after = interval(trace, SIG7, SIG7)
    idle = interval(trace, SIG4 | SIG7 | BUSY, SIG7)
    end = interval(trace, BROKE, BROKE)
    offer = [before[0], after[1]] if before and after else None
    last_busy, cpu_idle = None, None
    for tap in trace:
        mask = tap["status"] & (SIG7 | BUSY)
        if mask == (SIG7 | BUSY):
            last_busy = tap["lo"]
        elif mask == SIG7 and last_busy is not None:
            last_busy = tap["previous"]
            cpu_idle = [last_busy, tap["hi"]]
            break
    service = cpu_idle or ([offer[0], idle[1]] if idle and offer else None)
    publication = [cpu["writebacks"][0][0], cpu["ordered"]]
    first = row["line_offset"] // 4
    patterns = ["N" if v == 0x71920000 + i else "O" if v == 0x25bd0000 + first + i else "?"
                for i, v in enumerate(row["copied"])]
    row.update(
        release_age=age(release, row["edge"]),
        short_slot=interval(trace, SIG4, SIG4),
        short_first_idle=interval(trace, SIG5, SIG5),
        rd_len=offer,
        last_busy=last_busy,
        public_idle=cpu_idle,
        local_idle=idle,
        completion=service,
        broke=end,
        publication=publication,
        order_vs_offer=age(publication, offer) if offer is not None else None,
        order_vs_idle=age(publication, idle) if idle is not None else None,
        release_to_offer=age(offer, release) if offer is not None else None,
        release_to_completion=age(service, release) if service is not None else None,
        release_to_broke=age(end, release) if end is not None else None,
        release_to_writebacks=[age(wb, release) for wb in cpu["writebacks"]],
        release_to_publication=age(publication, release),
        tags=["".join(patterns[:4]), "".join(patterns[4:])],
    )
    return row



def matched_opening(a, b):
    if a["vi"]["beam_before"] != b["vi"]["beam_before"]:
        return None, [None, None]
    launch = overlap(a["release_age"], b["release_age"])
    writebacks = [overlap(x, y) for x, y in zip(a["release_to_writebacks"],
                                               b["release_to_writebacks"], strict=True)]
    return launch, writebacks


def actual_publication_pairs(rows):
    """Join prefix visits by both realized CACHE brackets and release phase."""
    pairs = []
    for visit in (0, 1):
        eligible = [r for r in rows if r["cpu"]["complete"] and r["visit"] == visit
                    and not r["quiet"] and r["planned"] >= 0]
        no_short = [r for r in eligible if not r["short_imem"]]
        short = [r for r in eligible if r["short_imem"]]
        for a in short:
            for b in no_short:
                if a["line_offset"] != b["line_offset"]:
                    continue
                launch, writebacks = matched_opening(a, b)
                if launch and all(writebacks):
                    pairs.append(dict(visit=visit, line_offset=a["line_offset"],
                                      short_gate=a["planned"], nop_gate=b["planned"],
                                      common_release=launch, common_writebacks=writebacks,
                                      short_tags=a["tags"], nop_tags=b["tags"],
                                      signed_rd_len=contrast(a["release_to_offer"], b["release_to_offer"]),
                                      signed_drain=contrast(a["release_to_completion"],
                                                            b["release_to_completion"])))
    return pairs


def placement_pairs(rows):
    """Join different line placements after matching both CACHE brackets."""
    pairs = []
    inside = [r for r in rows if r["cpu"]["complete"] and r["line_offset"] == 0x60]
    boundary = [r for r in rows if r["cpu"]["complete"] and r["line_offset"] == 0x70]
    for a in inside:
        for b in boundary:
            if any(a[k] != b[k] for k in ("visit", "short_imem", "quiet")):
                continue
            launch, writebacks = matched_opening(a, b)
            if launch and all(writebacks):
                pairs.append(dict(visit=a["visit"], short_imem=a["short_imem"], quiet=a["quiet"],
                                  inside_gate=a["planned"], boundary_gate=b["planned"],
                                  common_release=launch, common_writebacks=writebacks,
                                  inside_tags=a["tags"], boundary_tags=b["tags"],
                                  inside_minus_boundary_offer=contrast(a["release_to_offer"], b["release_to_offer"])
                                  if not a["quiet"] else None,
                                  inside_minus_boundary_completion=contrast(a["release_to_completion"],
                                                                           b["release_to_completion"])
                                  if not a["quiet"] else None))
    return pairs


def crossover(a, b, launch, writebacks):
    # Common aperture of the four physical +2208 pairs in the DLR1 archive.
    if a["planned"] != 2208 or a["quiet"] or a["line_offset"] != 0x70:
        return None
    matched = bool(launch and all(writebacks) and overlap(launch, [1204, 1236]) and
                   overlap(writebacks[0], [2227, 2232]) and overlap(writebacks[1], [2233, 2239]))
    return dict(matched=matched,
                passed=(a["tags"] == ["NNNN", "NNNN"] and b["tags"] == ["OOOO", "OOOO"]) if matched else None,
                short_tags=a["tags"], nop_tags=b["tags"])


def decode_single(rows, packet, payload_end, source):
    """Retain the raw words and join only intersecting measured apertures."""
    extras = packet[payload_end:-SINGLE_READ_PC.size]
    errors = []
    for i, (row, words) in enumerate(zip(rows, SINGLE_EXTRA.iter_unpack(extras), strict=True)):
        address, *prior = words[:13]
        read = words[13:15]
        value, dirty_tag, clean_tag = words[15:18]
        copied, backing, sham = words[18:30], words[30:42], words[42:46]
        offset, quiet, planned = SINGLE_VISIT[(i if i < len(SINGLE_VISIT) else len(rows) - i - 1)]
        row.update(single=dict(sham_address=address, prior=prior, read=read, value=value,
                               dirty_tag=dirty_tag, clean_tag=clean_tag,
                               copied=copied, backing=backing, sham=sham))
        if not row["cpu"]["complete"]:
            continue
        if (row["line_offset"], row["quiet"], row["planned"], row["gate"], row["short_imem"], row["visit"]) != (
                offset, quiet, planned, planned, 1, i // len(SINGLE_VISIT)):
            errors.append(f"{i}: single-line scope order")
        if address & 0x1fffffff != source + 0x180:
            errors.append(f"{i}: clean sham address")
        tags = []
        for line, line_offset in enumerate(SINGLE_OFFSETS):
            pattern = []
            for word in range(4):
                original = 0x25bd0000 + line_offset // 4 + word
                new = 0x71920000 + word
                j = line * 4 + word
                chosen = line_offset == row["line_offset"]
                if prior[j] != original or backing[j] != (new if chosen else original):
                    errors.append(f"{i}: prior or settled backing at {line_offset + 4 * word:#x}")
                if copied[j] == original:
                    pattern.append("O")
                elif chosen and copied[j] == new:
                    pattern.append("N")
                else:
                    pattern.append("?")
                    errors.append(f"{i}: copied word at {line_offset + 4 * word:#x}")
            tags.append("".join(pattern))
        row["tags"] = tags
        row["selected_tags"] = tags[SINGLE_OFFSETS.index(offset)]
        row["single"]["read_age"] = age(read, row["cpu"]["release"])
        row["single"]["read_after_sync"] = [delta(t, row["cpu"]["ordered"]) for t in read]
    complete = [r for r in rows if r["cpu"]["complete"]]
    placements, observer_controls = [], []
    for i, a in enumerate(complete):
        for b in complete[i + 1:]:
            same_address = a["line_offset"] == b["line_offset"]
            same_observer = a["quiet"] == b["quiet"]
            if a["visit"] != b["visit"] or same_address == same_observer:
                continue
            launch, writebacks = matched_opening(a, b)
            if not launch or not all(writebacks):
                continue
            if same_observer:
                first, second = sorted((a, b), key=lambda row: row["line_offset"])
            else:
                first, second = (a, b) if a["quiet"] else (b, a)
            comparison = dict(
                visit=first["visit"], offsets=[first["line_offset"], second["line_offset"]],
                planned=[first["planned"], second["planned"]], quiet=[first["quiet"], second["quiet"]],
                common_release=launch, common_writebacks=writebacks,
                patterns=[first["selected_tags"], second["selected_tags"]],
                signed_ordered_read=contrast(first["single"]["read_age"], second["single"]["read_age"]),
                signed_rd_len=contrast(first["release_to_offer"], second["release_to_offer"])
                if not first["quiet"] and not second["quiet"] else None,
                signed_drain=contrast(first["release_to_completion"], second["release_to_completion"])
                if not first["quiet"] and not second["quiet"] else None,
            )
            (placements if same_observer else observer_controls).append(comparison)
    return dict(ordered_read_pc=SINGLE_READ_PC.unpack_from(packet, len(packet) - SINGLE_READ_PC.size)[0],
                errors=errors, placement_pairs=placements, quiet_controls=observer_controls)


def decode(packet):
    h = HEADER.unpack_from(packet)
    (magic, stride, total, complete, flags, source, dest, imem, dmem, short, code, release_pc,
     wb0_pc, wb1_pc, status_pc, short_pc, offer_pc, break_pc, offset, work, beam, launch_age) = h
    single = magic == 0x444c5233
    payload_end = HEADER.size + total * stride
    trailing = total * SINGLE_EXTRA.size + SINGLE_READ_PC.size if single else 0
    if ((magic, total) not in ((0x444c5231, 80), (0x444c5232, 96), (0x444c5233, 2 * len(SINGLE_VISIT)))
            or stride != ROW.size or complete > total or len(packet) != payload_end + trailing):
        raise ValueError("Invalid late refill packet layout")
    rows = [decode_row(w, source) for w in ROW.iter_unpack(packet[HEADER.size:payload_end])]
    result = dict(
        sha256=sha256(packet).hexdigest(), profile=f"DLR{magic & 0xf}", total=total, complete=complete,
        failed=flags, placement=dict(donor=source, dmem_target=dest, imem=imem, dmem=dmem, short_imem=short, cpu=code),
        pcs=dict(release=release_pc, first_writeback=wb0_pc, last_writeback=wb1_pc,
                 status=status_pc, short_imem=short_pc, refill=offer_pc, break_pc=break_pc),
        line_offset=offset, work=work, beam=beam, launch_age=launch_age, rows=rows,
    )
    if single:
        result.update(decode_single(rows, packet, payload_end, source))
        result["pcs"]["ordered_read"] = result.pop("ordered_read_pc")
        return result
    paired = {}
    for r in rows:
        if r["cpu"]["complete"]:
            key = r["visit"], r["gate"], r["quiet"], r["line_offset"]
            paired.setdefault(key, {})[r["short_imem"]] = r
    comparisons, quiet_controls = [], []
    for (visit, gate, quiet, offset), arms in sorted(paired.items()):
        if arms.keys() == {0, 1}:
            a, b = arms[1], arms[0]
            launch, writebacks = matched_opening(a, b)
            comparisons.append(dict(visit=visit, gate=gate, quiet=quiet, line_offset=offset, planned=a["planned"],
                                    common_release=launch, common_first_writeback=writebacks[0],
                                    common_writebacks=writebacks, crossover=crossover(a, b, launch, writebacks),
                                    short_minus_nop_offer=contrast(a["release_to_offer"], b["release_to_offer"]),
                                    short_minus_nop_completion=contrast(a["release_to_completion"],
                                                                       b["release_to_completion"]),
                                    short_minus_nop_publication=contrast(a["release_to_publication"],
                                                                        b["release_to_publication"])))
        if quiet and (observer := paired.get((visit, gate, 0, offset))):
            for short_imem in sorted(arms.keys() & observer.keys()):
                a, b = arms[short_imem], observer[short_imem]
                launch, writebacks = matched_opening(a, b)
                quiet_controls.append(dict(visit=visit, gate=gate, line_offset=offset, short_imem=short_imem,
                                           common_release=launch, common_first_writeback=writebacks[0],
                                           common_writebacks=writebacks,
                                           quiet_minus_poll_publication=contrast(a["release_to_publication"],
                                                                                 b["release_to_publication"]),
                                           quiet_tags=a["tags"], polled_tags=b["tags"]))
    result.update(prefix_pairs=comparisons, quiet_controls=quiet_controls,
                  actual_publication_pairs=actual_publication_pairs(rows), placement_pairs=placement_pairs(rows))
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true", help="require the guest checks and all matched apertures")
    args = p.parse_args()
    result = decode(args.packet.read_bytes())
    print(json.dumps(result, indent=2))
    if result["profile"] == "DLR3":
        return bool(args.check and (result["failed"] or result["complete"] != result["total"] or result["errors"] or
                                    any(row["failed"] for row in result["rows"])))
    return bool(args.check and (result["failed"] or result["complete"] != result["total"] or
                               any(x["failed"] for x in result["rows"]) or
                               len(result["prefix_pairs"]) != result["total"] // 2 or
                               any(not x["common_release"] or
                                   (x["crossover"] is not None and x["crossover"]["passed"] is False)
                                   for x in result["prefix_pairs"])))


if __name__ == "__main__":
    raise SystemExit(main())
