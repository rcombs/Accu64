#!/usr/bin/env python3
"""Decode #1402 AIF1 and AIF2, retaining separate AI_LEN, BUSY and MI.AI apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">23I")
TRIAL = Struct(">67I")
LENGTHS = (16, 128, 2112)
AGES = (65536, 66304)
CUTS = tuple((name, delay, address) for name, address, delays in (
    ("len", 0xa4500004, (0, 12, 24, 48, 80, 128, 256, 512, 1024)),
    ("status", 0xa450000c, (0, 24, 96, 256)),
    ("mi", 0xa4300008, (0, 24, 96, 256, 512)),
) for delay in delays)
PER_VISIT = len(LENGTHS) * len(AGES) * len(CUTS)
ROWS = 2 * PER_VISIT
SCAN_AGES = (*range(65536, 66305, 128), 65536 + 2979, 66304 + 2979)
SCAN_SLOTS = tuple((1, phase, cut) for phase in range(len(SCAN_AGES)) for cut in range(4)) + tuple(
    (1, phase, cut) for phase in (0, 6) for cut in (9, 10, 13, 14))
LEGACY_SLOTS = tuple((li, phase, cut) for li in range(len(LENGTHS))
                     for phase in range(len(AGES)) for cut in range(len(CUTS)))
LINE_EDGES = Struct(">4I")
MI_AI = 4
BUSY = 0x40000000
FULL = 0x80000000


def ticks(end, start):
    return (end - start) & 0xffffffff


def elapsed(bracket, offer):
    return [ticks(bracket[0], offer[0]) - ticks(offer[1], offer[0]), ticks(bracket[1], offer[0])]


def snapshot(words):
    return dict(count=words[:2], status=words[2], length=words[3],
                confirmed=words[4], beam=words[5], mi=words[6])


def threshold(samples, offer, after):
    """Report last negative and first positive, allowing a one-sided observation."""
    negative = positive = None
    for sample in samples:
        state = after(sample["value"])
        if state is None:
            continue
        if state:
            positive = sample
            break
        negative = sample
    return dict(last_negative=negative, first_positive=positive,
                interval=[max(0, elapsed(negative["count"], offer)[0]) if negative else 0,
                          elapsed(positive["count"], offer)[1] if positive else None])


def edges(samples, offer, tap, length):
    if tap == "len":
        # Zero at the start can still be the idle readback, especially at LEN=16.
        seen = False
        known = []
        for sample in samples:
            seen |= sample["value"] != 0
            if seen:
                known.append(sample)
        return {f"minus_{beat}": threshold(known, offer, lambda x: x <= length - beat)
                for beat in (8, 16)}
    mask = BUSY if tap == "status" else MI_AI
    return {"busy" if tap == "status" else "raw_mi": threshold(samples, offer, lambda x: bool(x & mask))}


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated AI refill packet")
    magic, count, complete, flags, code, source, rate, bitrate, guards, *mode = HEADER.unpack_from(raw)
    scan = magic == 0x41494632
    slots, ages = (SCAN_SLOTS, SCAN_AGES) if scan else (LEGACY_SLOTS, AGES)
    per_visit = len(slots)
    trial_end = HEADER.size + 2 * per_visit * TRIAL.size
    if magic not in (0x41494631, 0x41494632) or (count, rate, bitrate) != (2 * per_visit, 1520, 22) or complete > count:
        raise ValueError("Wrong AI refill packet header")
    if len(raw) != trial_end + (count * LINE_EDGES.size if scan else 0):
        raise ValueError("Wrong AI refill packet size")
    rows, errors = [], []
    for i, words in enumerate(TRIAL.iter_unpack(raw[HEADER.size:trial_end])):
        visit, slot = divmod(i, per_visit)
        li, phase, cut = slots[slot]
        tap, delay, reg = CUTS[cut]
        sequence, failed, tap_code, age = words[:4]
        anchor, offer = words[4:6], words[17:19]
        address, length, due, sampled_reg, planned_delay = words[6:11]
        beam = dict(count=words[11:13], value=words[13])
        dac = dict(count=words[14:16], value=words[16], counter=words[16] & 0xffff)
        samples = [dict(count=words[j:j + 2], value=words[j + 2], elapsed=elapsed(words[j:j + 2], offer))
                   for j in range(19, 34, 3)]
        idle, service, drain = (snapshot(words[j:j + 7]) for j in (34, 41, 48))
        irq, ack, mi_after, peer = words[55:57], words[57:59], words[59], words[60:64]
        beam_after = dict(count=words[64:66], value=words[66])
        settled = bool(drain["count"][1] and irq[1] and ack[1])
        if sequence:
            expected = i + 1 if visit == 0 else count - slot
            if sequence != expected or tap_code != ("len", "status", "mi").index(tap) or age != ages[phase]:
                errors.append(f"{i}: reciprocal order")
            if failed:
                errors.append(f"{i}: guest flags {failed:#x}")
        if settled:
            if (address, length, sampled_reg, planned_delay, ticks(due, anchor[1])) != (
                    source, LENGTHS[li], reg, delay, age):
                errors.append(f"{i}: offer or tap layout")
            if idle["length"] or (idle["status"] | idle["confirmed"] | dac["value"]) & (BUSY | FULL):
                errors.append(f"{i}: idle FIFO")
            if drain["length"] or (drain["status"] | drain["confirmed"]) & (BUSY | FULL):
                errors.append(f"{i}: terminal FIFO")
            if (idle["mi"] | drain["mi"] | mi_after) & MI_AI or not service["mi"] & MI_AI:
                errors.append(f"{i}: MI transition or ACK")
        rows.append(dict(visit=visit, length=LENGTHS[li], phase=phase, tap=tap, delay=delay, sequence=sequence,
                         flags=failed, settled=settled, anchor=anchor, offer=offer, due=due,
                         opening=[ticks(offer[0], anchor[1]), ticks(offer[1], anchor[0])],
                         beam=beam, beam_after=beam_after, dac=dac, samples=samples,
                         edges=edges(samples, offer, tap, length) if offer[1] else {},
                         idle=idle, service=service, drain=drain, irq=irq, irq_elapsed=elapsed(irq, offer),
                         ack=ack, mi_after=mi_after, peer=peer))
        if scan:
            a, b, c, d = LINE_EDGES.unpack_from(raw, trial_end + i * LINE_EDGES.size)
            rows[-1]["planned_age"] = ages[phase]
            rows[-1]["line_edges"] = {42: (a, b), 44: (c, d)}
            if settled and not (2800 <= ticks(c, b) <= ticks(d, a) <= 3200):
                errors.append(f"{i}: scanline reference interval")
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, guards=guards,
                code=code, source=source, rate=rate, bitrate=bitrate, mode=mode, rows=rows, errors=errors)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the physical guest verdict")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["complete"] != len(data["rows"]) or data["flags"] or data["guards"] or data["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
