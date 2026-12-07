#!/usr/bin/env python3
"""Decode tagged TMEM readback after narrow LoadTile commands."""
import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x544c5431
SIZE = 59776
REVERSED_T_SIZE = 26200
TEXELS = 2048
MODES = ("seed", "rgba16-origin", "rgba8-origin", "rgba16-offset", "rgba8-offset",
         "four-origin", "four-offset")
GEOMETRY = ((0, 0, 0), (16, 0, 0), (8, 0, 0), (16, 1, 8), (8, 1, 8), (4, 0, 0), (4, 1, 8))
PHASES = ("upload", "readback")
REVERSED_MODES = ("nop", "rgba16-origin", "yuv4-reversed-t")
REVERSED_GEOMETRY = ((0, 0, 0x2f), (16, 0, 0), (4, 0, 0x2f))
REVERSED_TARGETS = ((0, 0), (0xf4000000, 0x0000c00c), (0x34353637, 0x38394142))
DPC = ("start", "end", "current", "status", "mi", "clock", "buffer_busy", "pipe_busy", "tmem")


def tag(seed, i):
    return 0x6001 | (((i * 621 + 143) & 2047) << 1) if seed else 0x2001 | (i << 1)


def source_word(i):
    return 0xa001 | (((i * 293 + 17) & 2047) << 1)


SOURCE_INDEX = {source_word(i): i for i in range(1024)}


def difference(later, earlier):
    if later is None or earlier is None:
        return None
    return [later[0] - earlier[1], later[1] - earlier[0]]


def aperture(origin, lo, hi, offer):
    if not hi:
        return None
    if lo > hi:
        raise ValueError("Invalid Count bracket")
    return dict(stamps=[(origin + lo) & 0xffffffff, (origin + hi) & 0xffffffff],
                from_end_offer=difference([lo, hi], offer))


def phase(raw, offset):
    origin, lo, hi, fetch_lo, fetch_hi, dp_lo, dp_hi, ack, *registers = struct.unpack_from(
        ">17I", raw, offset)
    if not hi:
        return None
    offer = [lo, hi]
    return dict(end_offer=aperture(origin, lo, hi, [0, 0])["stamps"],
                terminal_current=aperture(origin, fetch_lo, fetch_hi, offer),
                raw_dp=aperture(origin, dp_lo, dp_hi, offer),
                terminal_to_dp=difference([dp_lo, dp_hi], [fetch_lo, fetch_hi])
                if fetch_hi and dp_hi else None,
                settled=dict(zip(DPC, registers, strict=True)), post_ack_mi=ack)


def trial(raw, number, reversed_t=False):
    phases = (*PHASES, "prime") if reversed_t else PHASES
    modes, geometry = (REVERSED_MODES, REVERSED_GEOMETRY) if reversed_t else (MODES, GEOMETRY)
    offset = 88 + number * 4352 if reversed_t else 80 + number * 4264
    mode, seed, bits, t, tmem, failure, guards, source_mismatches = struct.unpack_from(">8I", raw, offset)
    if (mode, seed) != divmod(number, 2) or (bits, t, tmem) != geometry[mode]:
        raise ValueError(f"Wrong trial identity for slot {number}")
    samples = {name: phase(raw, offset + 32 + i * 68) for i, name in enumerate(phases)}
    pixels = struct.unpack_from(">2048H", raw, offset + 32 + len(phases) * 68)
    row = dict(mode=modes[mode], seed=seed, bits=bits, t=t, tmem_qword=tmem, failure=failure,
               source_mismatches=source_mismatches, frame_guard_mismatches=guards,
               phases=samples, pixels=list(pixels))
    if reversed_t:
        w0, w1, errors, marker_guards, marker = struct.unpack_from(">5I", raw, offset + 4332)
        if (w0, w1) != REVERSED_TARGETS[mode]:
            raise ValueError(f"Unexpected load command in slot {number}")
        row.update(load_command=[w0, w1], marker=marker, marker_mismatches=errors,
                   marker_guard_mismatches=marker_guards)
        if samples["prime"] and samples["upload"]:
            row["upload_tmem_counter_delta"] = (samples["upload"]["settled"]["tmem"] -
                                                samples["prime"]["settled"]["tmem"])
    return row


def decode(raw):
    if len(raw) not in (SIZE, REVERSED_T_SIZE):
        raise ValueError(f"Unexpected packet size {len(raw)}")
    (magic, version, ready, failed, completed, tv, source, primer, frame, upload, copy,
     sp, dpc, mi, pi, si, ai, ai_len, vi, timeout) = struct.unpack_from(">20I", raw)
    reversed_t = len(raw) == REVERSED_T_SIZE
    if (magic, version, ready) != (MAGIC, 2 if reversed_t else 1, 1) or completed > (6 if reversed_t else 14):
        raise ValueError("Invalid LoadTile report header")
    addresses = dict(source=source, primer=primer, frame=frame, upload=upload, copy=copy)
    if reversed_t:
        addresses["prime"], addresses["marker"] = struct.unpack_from(">2I", raw, 80)
    return dict(failed=failed, completed=completed, tv=tv, vi_control=vi, timeout=timeout,
                addresses=addresses, entry=dict(sp=sp, dpc=dpc, mi=mi, pi=pi, si=si, ai=ai, ai_len=ai_len),
                trials=[trial(raw, n, reversed_t) for n in range(completed)])


def completed_phase(p):
    return bool(p and p["terminal_current"] and p["raw_dp"] and not p["post_ack_mi"] & 0x20)


def mapped_words(row):
    if not completed_phase(row["phases"]["readback"]):
        return None
    return [{"address": i, "seed_word": tag(row["seed"], i), "pixel": word,
             "source_halfword": SOURCE_INDEX.get(word)}
            for i, word in enumerate(row["pixels"]) if word != tag(row["seed"], i)]


def local_rows(row):
    if not completed_phase(row["phases"]["readback"]):
        return None
    first = row["tmem_qword"]
    result = []
    footprint = 7 if row["bits"] == 4 else 4
    for relative in range(-1, footprint + 1):
        qword = (first + relative) % 512
        actual = row["pixels"][qword * 4:qword * 4 + 4]
        changed = [w != tag(row["seed"], qword * 4 + i) for i, w in enumerate(actual)]
        result.append(dict(qword=qword, load_row=relative if 0 <= relative < 4 else None,
                           requested_source_row=row["t"] + relative if 0 <= relative < 4 else None,
                           extra_qword=relative - 4 if 4 <= relative < footprint else None,
                           readback_row=qword // 8, words=actual, changed=changed,
                           source_halfwords=[SOURCE_INDEX.get(w) if diff else None
                                             for w, diff in zip(actual, changed, strict=True)]))
    return result


def summarize(result):
    by_key = {(row["mode"], row["seed"]): row for row in result["trials"]}
    trials = []
    for row in result["trials"]:
        summary = {k: v for k, v in row.items() if k != "pixels"}
        changed = mapped_words(row)
        summary["changed_halfwords"] = len(changed) if changed is not None else None
        summary["writes"] = changed
        if "load_command" not in row:
            summary["local_rows_and_neighbors"] = local_rows(row)
        if row["bits"] == 4 and changed is not None and "load_command" not in row:
            geometry = row["mode"].split("-")[1]
            base = row["tmem_qword"] * 4
            summary["matched_control"] = {}
            for bits in (8, 16):
                control = by_key[f"rgba{bits}-{geometry}", row["seed"]]["pixels"]
                summary["matched_control"][str(bits)] = {
                    "first_four_qwords_match": row["pixels"][base:base + 16] == control[base:base + 16],
                    "full_readback_matches": row["pixels"] == control,
                }
        trials.append(summary)
    return dict(failed=result["failed"], completed=result["completed"], addresses=result["addresses"],
                trials=trials)


def check_completion(result):
    a = result["addresses"]
    reversed_t = "prime" in a
    expected_count = 6 if reversed_t else 14
    completion_failure = result["failed"] & ~16 if reversed_t else result["failed"]
    if result["tv"] != 1 or result["vi_control"]:
        raise ValueError("Expected quiet NTSC video")
    aligned = ("source", "primer", "frame", "marker") if reversed_t else ("source", "primer", "frame")
    if any(a[k] & 63 for k in aligned):
        raise ValueError("Source or surface lost alignment")
    ranges = {"prime": (a["prime"], 56), "upload": (a["upload"], 112)} if reversed_t else {
        "upload": (a["upload"], 96),
    }
    ranges["readback"] = (a["copy"], 72)
    for row in result["trials"]:
        if row["source_mismatches"] or row["frame_guard_mismatches"] or row.get("marker_guard_mismatches", 0):
            raise ValueError(f"RDRAM guard failed for {row['mode']}, seed {row['seed']}")
        for name, (start, size) in ranges.items():
            p = row["phases"][name]
            if not p or not p["terminal_current"]:
                raise ValueError(f"No terminal CURRENT for {row['mode']}, {name}")
            if not p["raw_dp"]:
                raise ValueError(f"No raw MI.DP for {row['mode']}, {name}")
            if p["post_ack_mi"] & 0x20:
                raise ValueError(f"MI.DP remained set on ACK for {row['mode']}, {name}")
            s = p["settled"]
            if ((s["start"], s["end"], s["current"]) != (start, start + size, start + size)
                    or s["status"] & 0x742 or not s["mi"] & 0x20):
                raise ValueError(f"Incorrect DPC tuple for {row['mode']}, {name}")
    if completion_failure or result["completed"] != expected_count:
        raise ValueError(f"Guest failure {result['failed']:#x}; completed {result['completed']} of {expected_count}")


def expected_pixels(row):
    pixels = [tag(row["seed"], i) for i in range(TEXELS)]
    if not row["bits"] or row["mode"] == "yuv4-reversed-t":
        return pixels
    base = row["tmem_qword"] * 4
    stride = 64 if row["bits"] == 16 else 32
    for i in range(4):
        t = row["t"] + i
        swap = 2 * (t & 1)
        for lane in range(4):
            pixels[base + 4 * i + lane] = source_word(t * stride + (lane ^ swap))
    if row["bits"] == 4:
        # In the tested geometry the three additional readback qwords
        # are left rotations of the last nominal qword by 1, 2, 3 bytes.
        last = struct.pack(">4H", *pixels[base + 12:base + 16])
        for i in range(1, 4):
            offset = base + 12 + 4 * i
            pixels[offset:offset + 4] = struct.unpack(">4H", last[i:] + last[:i])
    return pixels


def check_contents(result):
    for row in result["trials"]:
        if "marker" in row and (row["marker_mismatches"] or row["marker"] != 0x003f):
            raise ValueError(f"No correct trailing marker for {row['mode']}, seed {row['seed']}")
        for i, (observed, expected) in enumerate(zip(row["pixels"], expected_pixels(row), strict=True)):
            if observed != expected:
                raise ValueError(f"{row['mode']} seed {row['seed']}: TMEM halfword {i:#05x} "
                                 f"read {observed:04x}, expected {expected:04x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="include all changed words and local neighbor rows")
    parser.add_argument("--check-completion", action="store_true",
                        help="check both DPC ranges, raw IRQs, ACKs and RDRAM guards")
    parser.add_argument("--check", action="store_true", help="also check all qualified TMEM halfwords and any trailing marker")
    args = parser.parse_args()
    try:
        decoded = decode(args.packet.read_bytes())
        if args.check or args.check_completion:
            check_completion(decoded)
        if args.check:
            check_contents(decoded)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(decoded) if args.summary else decoded, indent=2))


if __name__ == "__main__":
    main()
