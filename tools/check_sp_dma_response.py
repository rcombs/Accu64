#!/usr/bin/env python3
"""Decode the CACHE-independent #1508 incoming SP DMA response profile."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

GAPS = (0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64)
OBSERVERS = ("sham", "busy", "mem", "dram", "rd_len", "data")
TYPES = ("rsp-sham", "rsp-8", "rsp-16", "rsp-48", "cpu-8", "cpu-48")
LENGTHS = (0, 8, 16, 48, 8, 48)
CASES = tuple((mode, gap, obs) for mode in range(len(TYPES))
              for gap in (GAPS if mode < 4 else (0, 32))
              for obs in range(len(OBSERVERS)))
HEADER = struct.Struct(">4s28I")
ROW = struct.Struct(">32I")
SOURCE, DESTINATION, GUARD = 0x1e0000, 0x380, 0xa2df90c4
OPCODES = (0, 0x400f3000, 0x400f0000, 0x400f0800, 0x400f1000, 0x8c0f0380)
ADDRESSES = (0, 0xa4040018, 0xa4040000, 0xa4040004, 0xa4040008, 0xa4000380)
DEVICES = "vi_control h_start v_start beam ai_len ai_status dpc pi si mi".split()
ADDRESS_HEADER = struct.Struct(">4s80I")
ADDRESS_ROW = struct.Struct(">35I")
ADDRESS_CASES = tuple((gap, obs) for gap in range(5) for obs in (1, 3, 4)) + ((12, 5), (16, 5), (24, 5), (12, 0))
ADDRESS_MODES = {1: {"adjacent": 0, "spaced": 269},
                 2: {"adjacent": 0, "gap-1": 1, "gap-2": 2, "gap-4": 4, "spaced": 269}}
ADDRESS_SWEEP_CASES = tuple((gap, obs) for gap in range(2) for obs in (1, 3, 4)) + tuple(
    (gap, 5) for gap in (12, 14, 15, 16, 17, 18, 24)) + ((12, 0),)
VIDEO_MODES = ("disabled", "blank")


def tag(i):
    return 0x76a92d10 ^ (i * 0x0103070b)


def delta(end, start):
    return (end - start) & 0xffffffff


def expected_sample(length, cpu, gap, observer):
    if observer == "sham":
        return (0x5a5a,)
    if observer == "busy":
        return (int(bool(length) and (not cpu or gap == 0)),) if cpu or not length or gap <= 12 else (0, 1)
    if observer == "data":
        return (tag(0) if length and (cpu or gap >= 16) else GUARD,)
    if length and (cpu or gap >= 4):
        state = dict(mem=DESTINATION + length, dram=SOURCE + length, rd_len=0xff8)
    elif length and gap:
        state = dict(mem=DESTINATION, dram=SOURCE, rd_len=length - 8)
    else:
        state = dict(mem=0x448, dram=SOURCE + 0x88, rd_len=0xff8)
    if length and not cpu and 4 <= gap < GAPS[-1]:
        staged = dict(mem=DESTINATION, dram=SOURCE, rd_len=length - 8)
        return (state[observer], staged[observer])
    return (state[observer],)


def decode(raw):
    if len(raw) != HEADER.size + 2 * len(CASES) * ROW.size:
        raise ValueError(f"Invalid SP response packet size {len(raw)}")
    (magic, version, ready, failed, completed, source, destination, offer_pc, sample_pc,
     *devices) = HEADER.unpack_from(raw)
    if version not in (1, 2) or (magic, ready, source, destination, offer_pc, sample_pc) != (
            b"SDR2", 1, SOURCE, DESTINATION, 24, 28):
        raise ValueError("Invalid SP response header")
    errors = []
    if failed or completed != 2 * len(CASES):
        errors.append(f"Guest mask {failed:#x}, {completed}/{2 * len(CASES)} arms")
    before, after = (dict(zip(DEVICES, words, strict=True)) for words in (devices[:10], devices[10:]))
    for device in (before, after):
        if ((device["vi_control"], device["h_start"], device["v_start"]) != (0, 0, 0x03ff0000)
                or device["ai_len"] or device["ai_status"] & 0xc0000000
                or device["dpc"] & 0x742 or (device["pi"] | device["si"]) & 3 or device["mi"] & 1):
            errors.append(f"Device guards {device}")
    rows = {}
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, len(CASES))
        expected = visit * len(CASES) + (len(CASES) - slot if visit else slot + 1)
        (sequence, guest, mode, gap, observer, opcode, issue_lo, issue_hi, read_lo, read_hi, sample,
         raw_mi, status, mem, dram, rd_len, wr_len, ack, pc, *rest) = words
        payload, guard_errors = rest[:-1], rest[-1]
        kind, slots, obs = CASES[slot]
        key = (visit, TYPES[kind], slots, OBSERVERS[obs])
        length, cpu = LENGTHS[kind], kind >= 4
        if guest or (sequence, mode, gap, observer) != (expected, kind, slots, obs):
            errors.append(f"{key}: row order or guest mask {guest:#x}")
        if opcode != (ADDRESSES if cpu else OPCODES)[obs]:
            errors.append(f"{key}: observer instruction or address")
        if ((status & 0xf, raw_mi & 1, ack & 1, pc) != (1, 0, 0, 0) if cpu
                else (status & 0xf, raw_mi & 1, ack & 1, pc) != (3, 1, 0, 296)):
            errors.append(f"{key}: stopped SP and ACK")
        final_mem = DESTINATION + length if length else 0x448
        final_dram = SOURCE + length if length else SOURCE + 0x88
        if (mem, dram, rd_len, wr_len) != (final_mem, final_dram, 0xff8, 0xff8):
            errors.append(f"{key}: terminal SP cursors")
        if guard_errors or payload != [tag(w) if w < length // 4 else GUARD for w in range(12)]:
            errors.append(f"{key}: terminal data or guards")
        if not 0 < delta(issue_hi, issue_lo) < 512:
            errors.append(f"{key}: offer or release bracket")
        elapsed = None
        if cpu:
            elapsed = [delta(read_lo, issue_hi), delta(read_hi, issue_lo)]
            if not 0 <= elapsed[0] < elapsed[1] < 512:
                errors.append(f"{key}: CPU response bracket")
        elif version == 2:
            if not 0 < delta(read_hi, read_lo) < 128 or not 160 <= delta(issue_lo, read_hi) < 176:
                errors.append(f"{key}: refresh release anchor")
        elif read_lo or read_hi:
            errors.append(f"{key}: RSP slot unexpectedly has a CPU sample bracket")
        accepted = expected_sample(length, cpu, slots, OBSERVERS[obs])
        if sample not in accepted:
            errors.append(f"{key}: sampled {sample:#x}, expected {accepted}")
        rows[key] = dict(visit=visit, mode=TYPES[kind], gap=slots, observer=OBSERVERS[obs],
                         sequence=sequence, guest=guest, opcode_or_address=opcode, value=sample,
                         issue=[issue_lo, issue_hi], sample_count=[read_lo, read_hi] if cpu else None,
                         response=elapsed, refresh_edge=[read_lo, read_hi] if not cpu and version == 2 else None,
                         sp=[status, mem, dram, rd_len, wr_len, pc],
                         raw_mi=[raw_mi, ack], payload=payload, guard_errors=guard_errors)
    return dict(sha256=sha256(raw).hexdigest(), source=source, destination=destination, offer_pc=offer_pc,
                sample_pc=sample_pc, devices=[before, after], completed=completed, errors=errors, rows=rows)


def distributions(rows):
    for mode, gap, observer in CASES:
        counter = Counter(rows[visit, TYPES[mode], gap, OBSERVERS[observer]]["value"] for visit in range(2))
        yield dict(mode=TYPES[mode], gap=gap, observer=OBSERVERS[observer],
                   values=[dict(value=x, visits=n) for x, n in sorted(counter.items())])


def address_values(observer, gap, spaced, blank):
    primer = spaced and gap == 0
    retired = gap >= 4
    if observer == "dram":
        return (SOURCE + 0x88 if primer else SOURCE + 8 if retired else SOURCE,)
    if observer == "rd_len":
        return (0xff8 if primer or retired else 0,)
    if observer == "data" and blank and gap == 16:
        return (GUARD, tag(0))
    return expected_sample(8, False, gap, observer)


def sweep_values(observer, gap, address_gap, blank):
    if observer != "data":
        return address_values(observer, gap, bool(address_gap), blank)
    if not blank and gap in (17, 18):
        return (GUARD, tag(0))
    return (tag(0) if gap == 24 or (not blank and gap >= 16) else GUARD,)


def decode_address(raw):
    if len(raw) < ADDRESS_HEADER.size:
        raise ValueError(f"Invalid address spacing packet size {len(raw)}")
    (magic, version, ready, failed, completed, source, destination,
     early_pc, late_pc, offer_pc, sample_pc, end_pc, release_age, *devices) = ADDRESS_HEADER.unpack_from(raw)
    if version not in ADDRESS_MODES or (magic, ready, source, destination, early_pc, late_pc,
                                        offer_pc, sample_pc, end_pc) != (
            b"SDA1", 1, SOURCE, DESTINATION, 20, 1096, 1100, 1104, 1372):
        raise ValueError("Invalid address spacing header or RSP layout")
    cases = ADDRESS_SWEEP_CASES if version == 2 else ADDRESS_CASES
    modes = tuple(ADDRESS_MODES[version].items())
    cells = len(cases) * len(modes)
    total = 2 * len(VIDEO_MODES) * cells
    if len(raw) != ADDRESS_HEADER.size + total * ADDRESS_ROW.size:
        raise ValueError(f"Invalid address spacing packet size {len(raw)}")
    errors = []
    if failed or completed != total:
        errors.append(f"Guest mask {failed:#x}, {completed}/{total} arms")
    video = [devices[0:14], devices[14:28]]
    before = [dict(zip(DEVICES, devices[i:i + 10], strict=True)) for i in (28, 38)]
    after = [dict(zip(DEVICES, devices[i:i + 10], strict=True)) for i in (48, 58)]
    for i, (vis, pre, post) in enumerate(zip(video, before, after, strict=True)):
        expected_vi = (0x13016 if i else 0, 0, 0x002501ff if i else 0x03ff0000)
        if (vis[0], vis[9], vis[10]) != expected_vi or vis[1:4] != [0x1a0000, 320, 1023]:
            errors.append(f"{VIDEO_MODES[i]}: VI setup {vis}")
        for device in (pre, post):
            if ((device["vi_control"], device["h_start"], device["v_start"]) != expected_vi
                    or device["ai_len"] or device["ai_status"] & 0xc0000000
                    or device["dpc"] & 0x742 or (device["pi"] | device["si"]) & 3 or device["mi"] & 1):
                errors.append(f"{VIDEO_MODES[i]}: Device guards {device}")

    rows = {}
    for index, words in enumerate(ADDRESS_ROW.iter_unpack(raw[ADDRESS_HEADER.size:])):
        group, arm = divmod(index, len(cases))
        video_group, spacing = divmod(group, len(modes))
        visit, video_index = divmod(video_group, len(VIDEO_MODES))
        position = video_index * cells + arm * len(modes) + spacing
        expected_sequence = total - position if visit else position + 1
        mode_name, address_gap = modes[spacing]
        (sequence, guest, mode, gap, observer, opcode, issue_lo, issue_hi, read_lo, read_hi, sample,
         raw_mi, status, mem, dram, rd_len, wr_len, ack, pc, *tail) = words
        payload = tail[:12]
        guard, beam, anchor_lo, anchor_hi = tail[12:]
        slots, obs = cases[arm]
        name = OBSERVERS[obs]
        key = (visit, VIDEO_MODES[video_index], mode_name, slots, name)
        if guest or (sequence, mode, gap, observer, opcode) != (expected_sequence, spacing, slots, obs, OPCODES[obs]):
            errors.append(f"{key}: row order, observer or guest mask {guest:#x}")
        if (status & 0xf, raw_mi & 1, ack & 1, pc) != (3, 1, 0, end_pc):
            errors.append(f"{key}: stopped SP and ACK")
        if (mem, dram, rd_len, wr_len) != (DESTINATION + 8, SOURCE + 8, 0xff8, 0xff8):
            errors.append(f"{key}: terminal SP cursors")
        if guard or payload != [tag(0), tag(1)] + [GUARD] * 10:
            errors.append(f"{key}: terminal data or guards")
        age = [delta(issue_lo, anchor_hi), delta(issue_hi, anchor_lo)]
        if not (0 < delta(issue_hi, issue_lo) < 512 and release_age <= age[0] < release_age + 16):
            errors.append(f"{key}: release bracket {age}")
        if (video_index and (beam & 0x3fe != 192 or not 0 < delta(anchor_hi, anchor_lo) < 160)
                or not video_index and anchor_lo != anchor_hi or read_lo or read_hi):
            errors.append(f"{key}: launch anchor or RSP observer")
        accepted = (sweep_values(name, slots, address_gap, video_index) if version == 2
                    else address_values(name, slots, spacing, video_index))
        if sample not in accepted:
            errors.append(f"{key}: sampled {sample:#x}, expected {accepted}")
        row = dict(visit=visit, video=key[1], spacing=key[2], gap=slots, observer=name,
                   sequence=sequence, guest=guest, opcode=opcode, pc=sample_pc + 4 * slots, value=sample,
                   address_slots=address_gap, address_pc=late_pc - 4 * address_gap,
                   anchor=[anchor_lo, anchor_hi], issue=[issue_lo, issue_hi], response=age, beam=beam,
                   sp=[status, mem, dram, rd_len, wr_len, pc], raw_mi=[raw_mi, ack],
                   payload=payload, guard_errors=guard)
        rows[key] = row
    return dict(sha256=sha256(raw).hexdigest(), version=version, source=source, destination=destination, early_pc=early_pc,
                late_pc=late_pc, offer_pc=offer_pc, sample_pc=sample_pc, end_pc=end_pc, release_age=release_age,
                video=video, devices=[before, after], completed=completed, errors=errors, rows=rows)


def signed_difference(lhs, rhs):
    return [lhs[0] - rhs[1], lhs[1] - rhs[0]]


def spacing_pairs(rows):
    for (visit, video, mode, gap, name), adjacent in rows.items():
        if mode != "adjacent":
            continue
        for mode in ADDRESS_MODES[2]:
            if mode == "adjacent" or (visit, video, mode, gap, name) not in rows:
                continue
            spaced = rows[visit, video, mode, gap, name]
            age = signed_difference(spaced["response"], adjacent["response"])
            yield dict(visit=visit, video=video, gap=gap, observer=name, adjacent=adjacent["value"],
                       mode=mode, address_slots=spaced["address_slots"], spaced=spaced["value"],
                       release_delta=age, shared_aperture=age[0] <= 0 <= age[1])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    raw = args.packet.read_bytes()
    is_spacing = raw.startswith(b"SDA1")
    decoder = decode_address if is_spacing else decode
    report = decoder(raw)
    rows = report["rows"]
    comparisons = []
    for path in args.reference:
        ref = decoder(path.read_bytes())
        cuts = []
        for key, row in rows.items():
            control = ref["rows"][key]
            if row["value"] != control["value"] or row["response"] != control["response"]:
                signed = None
                if row["response"] and control["response"]:
                    signed = signed_difference(row["response"], control["response"])
                cuts.append(dict(key=key, tested=row["value"], reference=control["value"], signed_count=signed))
        comparisons.append(dict(sha256=ref["sha256"], errors=ref["errors"], changed_cuts=cuts))
    if is_spacing:
        report["pairs"] = list(spacing_pairs(rows))
    else:
        report["distributions"] = list(distributions(rows))
    report.update(rows=list(rows.values()), comparisons=comparisons)
    print(json.dumps(report, indent=2))
    return bool(report["errors"] or any(r["errors"] for r in comparisons))


if __name__ == "__main__":
    raise SystemExit(main())
