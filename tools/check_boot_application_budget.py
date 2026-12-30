#!/usr/bin/env python3
"""Decode the #1355 BCD1 application budget and fit its landing BANK observations."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct, pack

from analyze_boot_divider import (
    GROUP_MARKS, HEADERS, MARKER, as_phase, box, constrain, count_offset, decode_bytes, decode_marker,
    interval, ordinals, raw_bounds, runway_parity, shaped_bounds,
)
from check_boot_auto_mode import HEADER as AUTO_HEADER, SLOT as AUTO_SLOT, decode as decode_auto
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

PROFILES = (0x20, 0x21)
PRECLEAR_PROFILES = (0x22, 0x23)
CACHE_DRAIN_PROFILES = (0x24, 0x25)
CONTINUOUS_PROFILE = 0x31
PREPARE_PROFILES = (0x32, 0x33)
PREPARE_TRACE = Struct(">8I")
PRECLEAR_HEADER = Struct(">4s28I")
PRECLEAR_MARKS = 2 * GROUP_MARKS
PRECLEAR_FIT = Struct(">4i5I")
CACHE_DRAIN = Struct(">4s10I")
DIVIDER_START = 96
MARKERS_START = DIVIDER_START + HEADERS[2].size
CURRENT_START = MARKERS_START + 3 * GROUP_MARKS * MARKER.size
BUDGET_START = CURRENT_START + 96
BUDGET_HEADER = Struct(">4s34I")
DMA = Struct(">7I")
MANUAL = Struct(">64H")
COUNT_MASK = (1 << 32) - 1


def wait_delay(profile):
    return 900 if profile in (PROFILES[1], PRECLEAR_PROFILES[1], CACHE_DRAIN_PROFILES[1]) else 0


def continuous_compare_spacing(divider):
    first, second, sham = (tuple(b - a for a, b in zip(t, t[1:]))
                           for t in (divider["compare_first"], divider["compare"], divider["reset"]))
    if not 0 < sham[1] < 1024 or first[1] <= 0 or second[1] <= 0:
        return False
    if abs(first[1] - sham[1]) <= 1 and abs(second[1] - sham[1]) <= 1:
        return True
    ordinary, extensions = (15, 30, 15), ((15, 32, 14), (15, 32, 15))
    return sham == ordinary and (
        (first in extensions and second == ordinary) or (first == ordinary and second in extensions))


def decode_cache_drain(data, packet):
    (magic, d_clear, i_clear, stage2_wait, stage2_status, index, output, output_bytes,
     cache_done, segment_wait, segment_status) = CACHE_DRAIN.unpack(data)
    if magic != b"BCC1" or index + 1 != len(packet["pi"]):
        raise ValueError("Invalid BCD1 cache drain appendix")
    stage2, segment = packet["stage2"], packet["pi"][index]
    early = (stage2["after"], d_clear, i_clear, stage2_wait, stage2["drained"])
    late = (segment["after"], segment["decoded"], cache_done, segment_wait, segment["drained"])
    if (stage2["bytes"] != 0x968 or stage2["device"] != 0x10001e38
            or stage2["dram"] + stage2["bytes"] not in (0x80400000, 0x80800000)
            or not segment["decoded"] or not 0x80000000 <= output < 0x80800000
            or not 0 < output_bytes <= 0x80800000 - output or
            early != tuple(sorted(early)) or late != tuple(sorted(late))):
        raise ValueError("Invalid BCD1 cache drain layout or chronology")
    first_line = output & ~15
    lines = (output + output_bytes - first_line + 15) // 16
    return dict(
        stage2=dict(d_clear=d_clear, i_clear=i_clear, wait=stage2_wait, first_status=stage2_status,
                    first_dma_busy=bool(stage2_status & 1),
                    idx_base=0x80000000,
                    dcache=dict(bytes=8192, lines=512, line_bytes=16),
                    icache=dict(bytes=16384, lines=512, line_bytes=32),
                    intervals=dict(after_to_d=d_clear - stage2["after"], d_to_i=i_clear - d_clear,
                                   i_to_wait=stage2_wait - i_clear, wait_to_drain=stage2["drained"] - stage2_wait)),
        segment=dict(index=index, output=output, output_bytes=output_bytes, first_line=first_line,
                     line_bytes=16, lines=lines, cache_done=cache_done, wait=segment_wait,
                     first_status=segment_status, first_dma_busy=bool(segment_status & 1),
                     intervals=dict(after_to_decode=segment["decoded"] - segment["after"],
                                    decode_to_cache=cache_done - segment["decoded"],
                                    cache_to_wait=segment_wait - cache_done,
                                    wait_to_drain=segment["drained"] - segment_wait)),
    )


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1355, "BCD1"):
            raise ValueError("Expected a #1355 BCD1 mailbox")
    budget_size = BUDGET_HEADER.size + 24 * DMA.size + AUTO_HEADER.size + 4 * (AUTO_SLOT.size + MANUAL.size)
    record_end = BUDGET_START + budget_size
    version = int.from_bytes(data[4:8], "big")
    appendix = PRECLEAR_HEADER.size + PRECLEAR_MARKS * MARKER.size
    fit_end = record_end + appendix + PRECLEAR_FIT.size
    cache_end = fit_end + CACHE_DRAIN.size
    sizes = {7: (record_end,), 8: (record_end + appendix, fit_end), 9: (cache_end,)}
    if version == 13:
        from check_boot_horizontal_epoch import EPOCH_BYTES, decode_epoch
        epoch = decode_epoch(data[-EPOCH_BYTES:])
        data = data[:-EPOCH_BYTES]
    if version == 14:
        from check_boot_local_horizontal import LOCAL_BYTES, decode_local
        local = decode_local(data[-LOCAL_BYTES:])
        data = data[:-LOCAL_BYTES]
    if version == 15:
        from check_boot_compare_horizontal import COLD_BYTES, decode_cold
        cold = decode_cold(data[-COLD_BYTES:])
        data = data[:-COLD_BYTES]
    if version == 16:
        from check_boot_thermal import THERMAL_BYTES, decode_thermal
        thermal = decode_thermal(data[-THERMAL_BYTES:])
        data = data[:-THERMAL_BYTES]
    if version == 17:
        from check_boot_preenable_train import TRAIN_BYTES, decode_train
        train = decode_train(data[-TRAIN_BYTES:])
        data = data[:-TRAIN_BYTES]
    if version == 18:
        from check_boot_train_bank import CALIBRATION_BYTES, decode_calibration
        calibration = decode_calibration(data[-CALIBRATION_BYTES:])
        data = data[:-CALIBRATION_BYTES]
    if version == 19:
        from check_boot_first_handoff import HANDOFF_BYTES, decode_handoff
        handoff = decode_handoff(data[-HANDOFF_BYTES:])
        data = data[:-HANDOFF_BYTES]
    if version == 20:
        from check_boot_reset_grid_transfer import TRANSFER_BYTES, decode_transfer
        transfer = decode_transfer(data[-TRANSFER_BYTES:])
        data = data[:-TRANSFER_BYTES]
    if version == 12:
        if len(data) < cache_end + PREPARE_TRACE.size:
            raise ValueError("Missing BCD1 prepare trace")
        arm, entry, header_words, image_words, *stamps = PREPARE_TRACE.unpack(data[-PREPARE_TRACE.size:])
        trace = dict(selector=arm, entry=entry, header_words=header_words, image_words=image_words, stamps=stamps)
        data = data[:-PREPARE_TRACE.size]
        if arm not in PREPARE_PROFILES:
            raise ValueError("Invalid BCD1 prepare selector")
    if 10 <= version <= 20 and len(data) >= cache_end:
        from check_si_boot_phase import decode as decode_serial
        continuous = bool(transfer["timer"]["profile"] & 2) if version == 20 else version >= 11
        serial = decode_serial(data[cache_end:], continuous_count=continuous) if len(data) > cache_end else None
        data = data[:cache_end]
    elif len(data) not in sizes.get(version, ()):
        raise ValueError("Invalid BCD1 application budget layout")
    if data[:4] != b"BCD1":
        raise ValueError("Invalid BCD1 application budget layout")
    h = BUDGET_HEADER.unpack_from(data, BUDGET_START)
    magic, profile, flags, sp_count, pi_count = h[:5]
    profiles = {7: PROFILES, 8: PRECLEAR_PROFILES, 9: CACHE_DRAIN_PROFILES,
                10: CACHE_DRAIN_PROFILES[:1], 11: CACHE_DRAIN_PROFILES[:1],
                12: CACHE_DRAIN_PROFILES[:1], 13: CACHE_DRAIN_PROFILES[:1],
                14: CACHE_DRAIN_PROFILES[:1], 15: CACHE_DRAIN_PROFILES[:1],
                16: CACHE_DRAIN_PROFILES[:1], 17: CACHE_DRAIN_PROFILES[:1],
                18: CACHE_DRAIN_PROFILES[:1], 19: CACHE_DRAIN_PROFILES[:1],
                20: CACHE_DRAIN_PROFILES[:1]}[version]
    selector = trace["selector"] if version == 12 else CONTINUOUS_PROFILE if version == 11 else profile
    if version == 13:
        selector = epoch["profile"]
    if version == 14:
        selector = local["profile"]
    if version == 15:
        selector = cold["profile"]
    if version == 16:
        selector = thermal["profile"]
    if version == 17:
        selector = train["profile"]
    if version == 18:
        selector = calibration["profile"]
    if version == 19:
        selector = handoff["profile"]
    if version == 20:
        selector = transfer["timer"]["profile"]
    if (magic != b"BAP1" or profile not in profiles or not 0 < sp_count <= 12 or not 0 < pi_count <= 8
            or mailbox and mailbox["parameter"] != selector):
        raise ValueError("Invalid BCD1 application budget header")

    # The v7 prefix and automatic slot encoding are the original v2/v5 layouts.
    marks = HEADERS[2].unpack_from(data, DIVIDER_START)[2]
    prefix = data[:4] + pack(">I", 2) + data[8:MARKERS_START + marks * MARKER.size]
    divider = decode_bytes(prefix, profiles=profiles)
    offset = BUDGET_START + BUDGET_HEADER.size
    transfers = [dict(zip(("dram", "device", "bytes", "before", "after", "decoded", "drained"), row, strict=True))
                 for row in DMA.iter_unpack(data[offset:offset + 24 * DMA.size])]
    offset += 24 * DMA.size
    auto_end = offset + AUTO_HEADER.size + 4 * AUTO_SLOT.size
    auto = decode_auto(data[:4] + pack(">I", 5) + data[8:96] +
                       data[CURRENT_START:BUDGET_START] + data[offset:auto_end])
    manuals = list(MANUAL.iter_unpack(data[auto_end:record_end]))
    for slot in auto["slots"]:
        i = slot["chip_id"] // 2
        count = slot["trial"]["manual_trials"]
        chip = divider["chips"][i]
        slot["manual_steps"] = [dict(population=w >> 8, shifts=w & 255) for w in manuals[i][:count]]
        slot["manual_path_count"] = slot["start"] - chip["before"]
        slot["automatic_path_count"] = chip["after"] - slot["start"]
        slot["restoration_end"] = slot["restore"]["stamps"]["readback"]
    packet = dict(divider=divider, auto=auto, profile=profile, flags=flags, mailbox=mailbox,
                vi=dict(early=h[5:9], enable=h[9:13], landing=h[13:17]),
                clear_init=h[17], stage2_drained=h[18], stage3_enter=h[19], stage3_drained=h[20],
                landing=h[21], observed_end=h[22], handoff=h[23], wait=h[24:28], transport=h[28:31],
                compare_after_reset=h[31:35],
                sp=transfers[:sp_count], pi=transfers[12:12 + pi_count],
                stage2=transfers[20], phdr=transfers[21], cleanup=transfers[22:24])
    if version >= 8:
        early = PRECLEAR_HEADER.unpack_from(data, record_end)
        if early[0] != b"BPC1" or early[1] > PRECLEAR_MARKS:
            raise ValueError("Invalid BCD1 pre-clear header")
        rows = MARKER.iter_unpack(data[record_end + PRECLEAR_HEADER.size:record_end + appendix])
        packet["preclear"] = dict(count=early[1], span=early[2], enter=early[3], exit=early[4],
                                  ri=early[5:8], compare=early[8:11], vi=(early[11:17], early[17:23]),
                                  wait_landing=early[23:25], anchor=early[25:28], marker_end=early[28],
                                  markers=[decode_marker(i, w) for i, w in enumerate(rows) if i < early[1]])
        if len(data) >= fit_end:
            lo, ld, hi, hd, target, first, last, matches, parity = PRECLEAR_FIT.unpack_from(data, record_end + appendix)
            packet["guest_forecast"] = dict(period_ratios=((lo, ld), (hi, hd)), landing=target,
                                            first=first, last=last, matches=matches, parity=parity)
    if version >= 9:
        packet["cache_drain"] = decode_cache_drain(data[fit_end:], packet)
    if 10 <= version <= 20:
        packet["serial"] = serial
    if version >= 11 and continuous:
        packet["continuous_count"] = True
    if version == 12:
        packet["prepare"] = trace
    if version == 13:
        packet["horizontal_epoch"] = epoch
    if version == 14:
        packet["local_horizontal"] = local
    if version == 15:
        packet["compare_horizontal"] = cold
    if version == 16:
        packet["thermal"] = thermal
    if version == 17:
        packet["preenable_train"] = train
    if version == 18:
        packet["train_bank_calibration"] = calibration
    if version == 19:
        packet["first_handoff"] = handoff
    if version == 20:
        packet["reset_transfer"] = transfer
        packet["preenable_train"] = transfer["training"]
    return packet


def compatible_parity(previous, following, gap):
    if previous["suppressed"] or following["suppressed"]:
        return True
    return runway_parity(previous, following, gap)


def constrain_markers(regions, rows, origin, first, rotation):
    for row in rows:
        if row["suppressed"]:
            continue
        # The reused bounds are dyadic Count values. Convert them to
        # rationals before clipping successive rate/phase regions.
        bounds = (raw_bounds(row, origin) if rotation is None else shaped_bounds(row, origin, rotation))
        regions = [
            trimmed for region in regions for lo, hi in bounds
            if (trimmed := constrain(region, first + row["index"],
                                     None if lo is None else Fraction(lo),
                                     None if hi is None else Fraction(hi)))
        ]
    return regions


def fit_budget(packet, period, shaped):
    divider = packet["divider"]
    groups = [[r for r in divider["markers"] if r["group"] == g] for g in range(3)]
    if any(len(group) != GROUP_MARKS for group in groups):
        return []
    left, right, _ = divider["anchor"]
    origin = Fraction(left + right, 2)
    seed = box(tuple(map(Fraction, period)), left - origin - 32, right - origin + 32)
    span = divider["span"]
    training = [[r for r in group if (r["index"] + g) % 5 != 4] for g, group in enumerate(groups)]
    withheld = [[r for r in group if (r["index"] + g) % 5 == 4] for g, group in enumerate(groups)]
    if any(all(r["suppressed"] for r in group) for group in withheld):
        return []
    regions = []
    for rotation in range(3) if shaped else (None,):
        first = constrain_markers([seed], training[0], origin, 1, rotation)
        for middle in ordinals(span, period):
            if not compatible_parity(groups[0][-1], groups[1][0], middle - GROUP_MARKS):
                continue
            second = constrain_markers(first, training[1], origin, middle + 1, rotation)
            if not second:
                continue
            for last in ordinals(2 * span, period):
                if not compatible_parity(groups[1][-1], groups[2][0], last - middle - GROUP_MARKS):
                    continue
                for fitted in constrain_markers(second, training[2], origin, last + 1, rotation):
                    confirmed = [fitted]
                    for ordinal, markers in zip((1, middle + 1, last + 1), withheld, strict=True):
                        confirmed = constrain_markers(confirmed, markers, origin, ordinal, rotation)
                    regions.append((rotation, (1, middle + 1, last + 1), fitted, confirmed))
    return regions


def intervals(packet):
    d = packet["divider"]
    cpu = d["kernel_count"]
    last_old = d["reset"][1]

    def unwrap_before_reset(stamp):
        return last_old - ((last_old - stamp) & COUNT_MASK)

    normalized = dict(d, compare_first=tuple(map(unwrap_before_reset, d["compare_first"])),
                      compare=tuple(map(unwrap_before_reset, d["compare"])),
                      reset=(unwrap_before_reset(d["reset"][0]), *d["reset"][1:]))
    offset_detail = count_offset(normalized)
    offset = [0, 0] if packet.get("continuous_count") else offset_detail["count"]
    pre = [
        ("first", d["first"]), ("prepare_done", d["wait"]), ("compare_1", d["compare_first"][0]),
        ("compare_2", d["compare"][0]), ("reset_before", last_old),
    ]
    pre_unwrapped = [(label, unwrap_before_reset(stamp)) for label, stamp in pre]
    detail = []
    for slot in packet["auto"]["slots"]:
        i = slot["chip_id"] // 2
        detail.extend(((f"chip_{i}_manual", d["chips"][i]["before"]),
                       (f"chip_{i}_automatic", slot["start"]),
                       (f"chip_{i}_last_response", slot["stop_read"]),
                       (f"chip_{i}_decision", slot["stop"]),
                       (f"chip_{i}_restored", slot["restoration_end"])))
    for name in ("sp", "pi", "phdr", "stage2", "cleanup"):
        transfers = packet[name]
        for i, transfer in enumerate(transfers if isinstance(transfers, list) else [transfers]):
            for point in ("before", "after", "decoded", "drained"):
                if transfer[point]:
                    detail.append((f"{name}_{i}_{point}", transfer[point]))
    post = [
            ("reset_after", d["reset"][2]), ("compare_after_reset", packet["compare_after_reset"][0]),
            ("calibration_begin", d["calibration"][0]),
            ("calibration_end", d["calibration"][1]), ("refresh_enable", d["enable_store"]),
            ("copy_begin", d["install"][0]), ("copy_end", d["install"][1]), ("clear_entry", d["clear"][0]),
            ("clear_init", packet["clear_init"]), ("clear_first_offer", packet["sp"][0]["before"]),
            ("clear_last_offer", packet["sp"][-1]["after"]), ("clear_drained", d["clear"][2]),
            ("stage2_offer", cpu["stage2_offer"]), ("stage2_drained", packet["stage2_drained"]),
            ("stage2_entry", cpu["stage2_entry"]), ("transport_start", packet["transport"][0]),
            ("transport_ready", packet["transport"][1]), ("transport_end", packet["transport"][2]),
            ("stage3_enter", packet["stage3_enter"]),
            ("stage3_drained", packet["stage3_drained"]), ("wait_open", packet["wait"][0]),
            ("wait_close", packet["wait"][2]), ("landing", packet["landing"]),
            ("observer_done", packet["observed_end"]), ("handoff", packet["handoff"]),
            ("elf_entry", cpu["elf_count"]),
    ]

    def segments(stamps):
        return [dict(start=earlier, end=later, count=close - opening)
                for (earlier, opening), (later, close) in zip(stamps, stamps[1:])]

    bridge = [n + post[0][1] - last_old for n in offset]
    return dict(
        pre_reset=pre,
        pre_reset_unwrapped=pre_unwrapped,
        post_reset=post,
        pre_segments=segments(pre_unwrapped), reset_bridge_count=bridge, post_segments=segments(post),
        post_reset_detail=sorted(detail, key=lambda stamp: stamp[1]),
        count_write_offset=offset,
        count_write_offset_detail=offset_detail,
        first_to_landing=[packet["landing"] - unwrap_before_reset(d["first"]) + n for n in offset],
        first_to_elf=[cpu["elf_count"] - unwrap_before_reset(d["first"]) + n for n in offset],
        observer_to_elf=cpu["elf_count"] - packet["landing"],
    )


def project(packet, period):
    timeline = intervals(packet)
    d = packet["divider"]
    origin = Fraction(d["anchor"][0] + d["anchor"][1], 2)
    count_offset_range = timeline["count_write_offset"]
    packet["timeline"] = timeline
    packet["suppressed_markers"] = [
        dict(group=r["group"], index=r["index"], withheld=(r["group"] + r["index"]) % 5 == 4)
        for r in d["markers"] if r["suppressed"]
    ]
    result = {}
    for name, shaped in (("raw", False), ("ros1", True)):
        regions = fit_budget(packet, period, shaped)
        # Keep the complete train-only fit and every surviving subregion, rather
        # than collapsing an ordinal or a wrapping phase to its midpoint.
        result[name] = [
            dict(rotation=rotation, ordinals=ordinals_, period_count=interval([p for p, _ in training]),
                 train_polygon=training, exact_train_polygon=[tuple(map(str, pt)) for pt in training],
                 withheld_compatible=bool(held),
                 feasible=[
                     dict(polygon=region, exact_polygon=[tuple(map(str, pt)) for pt in region],
                          period_count=interval([p for p, _ in region]),
                          projections={
                              label: as_phase(region, origin - stamp, offset)
                              for samples, offset in ((timeline["pre_reset_unwrapped"], count_offset_range),
                                                      (timeline["post_reset"] + timeline["post_reset_detail"],
                                                       (Fraction(-1, 2), 0)))
                              for label, stamp in samples
                          },
                          zero_wait_landing=as_phase(region, origin - packet["landing"] +
                              wait_delay(packet["profile"]), (Fraction(-1, 2), 0)))
                     for region in held
                 ])
            for rotation, ordinals_, training, held in regions
        ]
    packet["clock_fits"] = result


def check(packet, require_shaped=True):
    d, auto = packet["divider"], packet["auto"]
    if (d["failed"] or d["flags"] or packet["flags"] or d["count"] != 60
            or not auto["slots"] or any(not slot["sequence_ok"] or not slot["order_ok"] for slot in auto["slots"])
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        raise ValueError("BCD1 application budget verdict failed")
    marks = packet["wait"]
    half_before = marks[1] - marks[0] - 1
    half_after = marks[3] - marks[2] - 1
    extra = wait_delay(packet["profile"])
    if (half_before not in (0, 1) or half_after not in (0, 1) or
            2 * (marks[2] - marks[0]) + half_after - half_before != 6 + 2 * extra):
        raise ValueError("BCD1 wait path length disagrees with the Count halves")
    timeline = packet["timeline"]
    segments = timeline["pre_segments"] + timeline["post_segments"]
    whole = sum(segment["count"] for segment in segments)
    if (any(segment["count"] < 0 for segment in segments) or
            [whole + bridge for bridge in timeline["reset_bridge_count"]] != timeline["first_to_elf"]):
        raise ValueError("BCD1 elapsed segments do not close the first-tap-to-ELF budget")
    if packet.get("continuous_count"):
        if not continuous_compare_spacing(d):
            raise ValueError("BCD1 continuous Count sham does not match the Compare cuts")
    if trace := packet.get("prepare"):
        start, header, vi, end = trace["stamps"]
        internal = not header and not vi if trace["selector"] == PREPARE_PROFILES[1] else start < header < vi < end
        if (not internal or not d["first"] < start < end < d["wait"]
                or not 0xb0001000 <= trace["entry"] < 0xb0010000 or trace["entry"] & 511
                or trace["header_words"] != HEADERS[2].size // 4 or not 0 < trace["image_words"] <= 40):
            raise ValueError("Invalid BCD1 prepare trace")
    for fit in ("raw", "ros1") if require_shaped else ("raw",):
        if not any(region["withheld_compatible"] for region in packet["clock_fits"][fit]):
            raise ValueError(f"No {fit} clock fits all withheld BANK observations")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = []
        for path in args.packets:
            packet = decode(path.read_bytes())
            packet["path"] = str(path)
            project(packet, (1960, 1984))
            if args.check:
                check(packet)
            packets.append(packet)
        print(json.dumps(packets, indent=2, default=float))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
