#!/usr/bin/env python3
"""Decode AAC1 register apertures and identify its guarded PCM markers."""

import argparse
from hashlib import sha256
import json
from math import cos, pi, sin, sqrt
from pathlib import Path
from struct import Struct
import wave

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">47I")
ROW = Struct(">142I")
BUSY = 0x40000000
FULL = 0x80000000
MI_AI = 4
COUNT_HZ = 46_875_000
PCM_BYTES = 4096
MODES = ("direct", "shifted", "queued", "idle")
OFFERS = ("marker", "previous", "successor")
EDGES = ("marker_on", "marker_off", "handoff", "successor_on", "drain")
ACKS = ("marker", "previous", "successor")
TONE_HZ = (500, 1000, 2000)


def reading(words):
    return dict(zip(("lo", "hi", "status", "length", "confirmed", "beam", "mi"), words, strict=True))


def decode(data):
    if data.startswith(b"ASMB"):
        header, data = decode_mailbox(data)
        if (header["id"], header["parameter"], header["status"], header["raw_magic"]) != (1402, 4, 0, "AAC1"):
            raise ValueError("Expected the #1402 AAC1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated AAC1 header")
    (magic, version, count, flags, stride, tv, dacrate, precision, size,
     base, next_address, shifted, marker, *state) = HEADER.unpack_from(data)
    if (magic, version, stride, dacrate, precision, size) != (0x41414331, 1, ROW.size, 1520, 15, PCM_BYTES):
        raise ValueError("Invalid AAC1 layout")
    if (base & 0x3fff or next_address != base + 0x8000 or shifted != next_address + 0x2000
            or marker != base + 0x10000 or count > 16 or len(data) != HEADER.size + count * stride):
        raise ValueError("Invalid AAC1 address plan or size")
    rows = []
    for i, offset in enumerate(range(HEADER.size, len(data), stride)):
        words = ROW.unpack_from(data, offset)
        mode, end, failed = words[:3]
        ordinal = min(i, 15 - i)
        expected_mode = ordinal if ordinal < 2 else 2 + ((ordinal - 2) & 1)
        expected_end = base + (0x1ff8, 0x2000, 0x4000)[(ordinal - 2) // 2] if ordinal >= 2 else 0
        if (mode, end) != (expected_mode, expected_end) or failed & ~flags:
            raise ValueError(f"Invalid AAC1 row {i + 1}")
        row = dict(row=i + 1, mode=MODES[mode], exclusive_end=end, flags=failed)
        cursor = 3
        row["offers"] = {}
        for name in OFFERS:
            lo, hi, due, address, length = words[cursor:cursor + 5]
            row["offers"][name] = dict(lo=lo, hi=hi, due=due, address=address, length=length,
                                       before=reading(words[cursor + 5:cursor + 12]),
                                       after=reading(words[cursor + 12:cursor + 19]))
            cursor += 19
        row["edges"] = {}
        for name in EDGES:
            row["edges"][name] = dict(before=reading(words[cursor:cursor + 7]),
                                      after=reading(words[cursor + 7:cursor + 14]))
            cursor += 14
        row["acks"] = {}
        for name in ACKS:
            row["acks"][name] = dict(zip(("lo", "hi", "before", "after"), words[cursor:cursor + 4], strict=True))
            cursor += 4
        rows.append(row)
    return dict(count=count, flags=flags, tv=tv, bytes=size, dacrate=dacrate, precision=precision,
                base=base, next=next_address, shifted=shifted, marker=marker, vi=state[:14],
                before=state[14:18], after=state[18:22], guards=state[22:26], pcm_errors=state[26],
                final=reading(state[27:34]), rows=rows, sha256=sha256(data).hexdigest())


def elapsed(end, start):
    return (end - start) & 0xffffffff


def check(packet):
    if (packet["count"] != 16 or packet["flags"] or packet["pcm_errors"] or
            packet["guards"] != [0x0001ffff, 0xfffe0000] * 2):
        errors = [(r["row"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"AAC1 register or guard checks failed, flags {packet['flags']:#x}, rows {errors}")
    settled = packet["final"]
    if (settled["status"] | settled["confirmed"]) & (BUSY | FULL) or settled["length"] or settled["mi"] & MI_AI:
        raise ValueError("AAC1 failed to finish idle with MI.AI acknowledged")
    for row in packet["rows"]:
        marker = row["offers"]["marker"]
        previous = row["offers"]["previous"]
        successor = row["offers"]["successor"]
        want = packet["shifted"] if row["mode"] == "shifted" else packet["next"]
        if (marker["address"], successor["address"], previous["address"]) != (
                packet["marker"], want, (row["exclusive_end"] - PCM_BYTES) if row["exclusive_end"] else 0):
            raise ValueError(f"Wrong AAC1 addresses at row {row['row']}")
        state = successor["before"]["status"] & (BUSY | FULL)
        expected = BUSY if row["mode"] == "queued" else 0
        if state != expected:
            raise ValueError(f"Wrong AAC1 pre-offer FIFO state at row {row['row']}")
        for name in ("marker_on", "successor_on"):
            service = row["edges"][name]["after"]
            if service["status"] & (BUSY | FULL) != BUSY or not (service["mi"] & MI_AI):
                raise ValueError(f"Missing AAC1 active IRQ witness at row {row['row']}")
        for name, witness in row["acks"].items():
            if name == "previous" and not row["exclusive_end"]:
                continue
            if not witness["before"] & MI_AI or witness["after"] & MI_AI:
                raise ValueError(f"Invalid AAC1 ACK at row {row['row']}")


def clock_center(stamp):
    return (stamp["lo"] + elapsed(stamp["hi"], stamp["lo"]) // 2) & 0xffffffff


def tone_segments(path):
    with wave.open(str(path), "rb") as stream:
        rate, channels = stream.getframerate(), stream.getnchannels()
        if stream.getsampwidth() != 2 or channels not in (1, 2) or rate < 8000:
            raise ValueError("Expected PCM16 mono or stereo WAV at 8 kHz or higher")
        size = rate // 250
        block = Struct("<" + "h" * (size * channels))
        weights = [tuple((cos(2 * pi * i * hz / rate), sin(2 * pi * i * hz / rate)) for i in range(size))
                   for hz in TONE_HZ]
        readings = []
        while len(raw := stream.readframes(size)) == block.size:
            pcm = block.unpack(raw)
            magnitudes = []
            for bank in weights:
                power = 0
                for channel in range(channels):
                    real = imag = 0.0
                    for value, (c, s) in zip(pcm[channel::channels], bank, strict=True):
                        real += value * c
                        imag += value * s
                    power += real * real + imag * imag
                magnitudes.append(sqrt(power) * 2 / size)
            readings.append(magnitudes)
    threshold = max(4.0, max((max(v) for v in readings), default=0) * 0.04)
    segments = []
    for i, magnitudes in enumerate(readings):
        index = max(range(len(TONE_HZ)), key=magnitudes.__getitem__)
        peak = magnitudes[index]
        competitor = max(v for j, v in enumerate(magnitudes) if j != index)
        if peak < threshold or peak < competitor * 2.5:
            continue
        if segments and segments[-1]["tone"] == index and segments[-1]["last"] == i - 1:
            segments[-1]["last"] = i
            segments[-1]["peak"] = max(peak, segments[-1]["peak"])
        else:
            segments.append(dict(tone=index, first=i, last=i, peak=peak))
    stable = []
    for segment in segments:
        start = segment["first"] * size / rate
        stop = (segment["last"] + 1) * size / rate
        if 0.020 <= stop - start <= 0.048:
            stable.append(dict(tone=segment["tone"], start=start, stop=stop, peak=segment["peak"]))
    return stable, dict(rate=rate, channels=channels, duration=len(readings) * size / rate, threshold=threshold)


def classify(packet, path):
    segments, metadata = tone_segments(path)
    markers = [s for s in segments if s["tone"] == 0]
    result = dict(wav_sha256=sha256(path.read_bytes()).hexdigest(), **metadata, segments=segments)
    if len(markers) != packet["count"]:
        return result | dict(validated=False, reason=f"Found {len(markers)} sync markers for {packet['count']} rows")
    rows = []
    first_clock = clock_center(packet["rows"][0]["offers"]["marker"])
    first_onset = markers[0]["start"]
    for row, sync in zip(packet["rows"], markers, strict=True):
        start_clock = clock_center(row["offers"]["marker"])
        prediction = first_onset + elapsed(start_clock, first_clock) / COUNT_HZ
        if abs(sync["start"] - prediction) > 0.012:
            return result | dict(validated=False, reason=f"Sync marker at row {row['row']} misses the Count sequence")
        active = row["edges"]["successor_on"]["after"]
        target = sync["start"] + elapsed(clock_center(active), start_clock) / COUNT_HZ
        candidates = [s for s in segments if s["tone"] != 0 and abs(s["start"] - target) <= 0.012]
        tone = candidates[0]["tone"] if len(candidates) == 1 else None
        address = {1: packet["next"], 2: packet["shifted"]}.get(tone)
        rows.append(dict(row=row["row"], sync=sync, predicted_successor=target, address=address,
                         observed=candidates[0] if address is not None else None))
    for row, observed in zip(packet["rows"], rows, strict=True):
        if row["mode"] in ("direct", "shifted"):
            expected = packet["shifted"] if row["mode"] == "shifted" else packet["next"]
            if observed["address"] != expected:
                return result | dict(validated=False, reason=f"Explicit played-address control fails at row {row['row']}", rows=rows)
    return result | dict(validated=all(row["address"] is not None for row in rows), rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require only guest register and buffer guards")
    parser.add_argument("--wav", type=Path, help="classify PCM from a capture of this exact run")
    parser.add_argument("--require-pcm", action="store_true", help="require a validated address for every row")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.check or args.require_pcm:
            check(result)
        if args.wav:
            result["audio"] = classify(result, args.wav)
        if args.require_pcm and not result.get("audio", {}).get("validated"):
            raise ValueError(result.get("audio", {}).get("reason", "PCM address coverage is pending"))
        print(json.dumps(result, indent=2))
    except (OSError, ValueError, wave.Error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
