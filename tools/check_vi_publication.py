#!/usr/bin/env python3
"""Decode #1234's timed publication and compact first-wrap packets."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct, error as StructError

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s68I")
SCOPE_ROW = Struct(">79I")
DEFAULT_ROW = Struct(">80I")
KINDS = ("alone", "current-control", "control-current", "serialized", "delayed",
         "stopped", "running", "enable-first", "enable-late")
STOP_AGES = (64, 448, 960, 1456)
CUTS = (-160, -64, -56, -48, -40, -32, -24, -16, -8, 0, 64, 160)
SCOUT_CUTS = (-160, -64, -24, -8, 0, 8, 24, 64, 160)
PUB_DELAYS = (0, 64, 112, 144, 256, 1024, 1824, 2304, 4096)
CURRENT = 0xa4400010


def difference(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def point(words):
    return dict(lo=words[0], hi=words[1], value=words[2])


def half(stamp):
    return difference(stamp[1], stamp[0]) - 1


def issue_phase(stamp, origin):
    return (2 * ((stamp[0] - origin) & 0xffffffff) + half(stamp) + 9) % 6


def read(words, origin):
    stamp = words[:6]
    opening, closing = half(stamp), half(stamp[3:])
    return dict(stamp=stamp, value=words[6], phase=issue_phase(stamp, origin),
                half=opening, close_half=closing, clocks=2 * difference(stamp[3], stamp[2]) + closing - opening)


def write(words, origin):
    return dict(stamp=words[:3], close=words[3], half=half(words), phase=issue_phase(words, origin))


def begin(words):
    origin, phase, age, read_at, first, second, serial, mode = words[:8]
    return dict(origin=origin, phase=phase, age=age, read_at=read_at, ports=[first, second], serial=serial, mode=mode,
                edge=[point(words[8:11]), point(words[11:14])], store=write(words[14:18], origin),
                reads=[read(words[18:25], origin), read(words[25:32], origin)])


def follow(words, origin):
    return dict(target=words[0], enable=words[1], delay=words[13],
                store=write(words[2:6], origin), read=read(words[6:13], origin))


def schedule(profile, version):
    cuts = SCOUT_CUTS if version == 1 else CUTS
    plan = []
    for age in STOP_AGES:
        plan.extend((kind, age, 1, cuts[0]) for kind in range(5))
        plan.extend((kind, age, boundary, cut) for kind in range(5, len(KINDS))
                    for boundary in (1, 2) for cut in cuts)
    windows = (0, 1)
    if profile % 2 == 0:
        windows = (1, 0)
        plan.reverse()
    return [(window, *cell) for window in windows for cell in plan]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 1234 or mailbox["status"]:
            raise ValueError("Expected a completed #1234 mailbox")
    (magic, version, profile, stride, count, flags, origin, elapsed, code,
     off, first, on, horizontal, *video) = HEADER.unpack_from(raw)
    compact = magic == b"VPD1" and profile == 0
    row_struct = DEFAULT_ROW if compact else SCOPE_ROW
    if (version not in (1, 2) or (not compact and (magic != b"VPS1" or profile not in (1, 2, 3, 4))) or
            stride != row_struct.size or HEADER.size + stride * count != len(raw) or
            horizontal != (2047 if profile < 3 else 3093) or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected #1234 packet layout")
    plan = None if compact else schedule(profile, version)
    if count > (8 * len(PUB_DELAYS) if compact else len(plan)):
        raise ValueError("Unexpected #1234 visit count")
    rows = []
    for i, w in enumerate(row_struct.iter_unpack(raw[HEADER.size:])):
        if compact:
            row = dict(index=i, flags=w[0], off_write=w[1], on_write=w[2], delay=PUB_DELAYS[i % len(PUB_DELAYS)],
                       window=i // (4 * len(PUB_DELAYS)), points=[point(w[k:k + 3]) for k in range(3, 12, 3)],
                       edges=[[point(w[k:k + 3]), point(w[k + 3:k + 6])] for k in range(12, 48, 6)],
                       first=begin(w[48:]))
        else:
            kind, window, bad, boundary, cut = w[:5]
            begin_run = begin(w[5:37])
            cut = difference(cut, 0)
            if (window, kind, begin_run["age"], boundary, cut) != plan[i]:
                raise ValueError(f"Unexpected visit schedule at row {i}")
            row = dict(index=i, kind=KINDS[kind], window=window, flags=bad, boundary=boundary, cut=cut,
                       first=begin_run, prior=follow(w[37:51], origin), resume=follow(w[51:65], origin),
                       late=follow(w[65:79], origin))
        rows.append(row)
    return dict(magic=magic.decode(), version=version, profile=profile, count=count, flags=flags, elapsed=elapsed,
                origin=origin, horizontal=horizontal, pcs=dict(code=code, off=off, first=first, on=on),
                saved=video[:14], armed=[video[14:28], video[28:42]], restored=video[42:],
                mailbox=mailbox, rows=rows)


def edge_age(observed, edge):
    return [difference(observed["stamp"][2], edge[1]["hi"]), difference(observed["stamp"][3], edge[0]["lo"])]


def off_age(observed, store):
    return [difference(observed["stamp"][2], store["close"]), difference(observed["stamp"][3], store["stamp"][2])]


def summarize(packet):
    classes = Counter()
    limits = dict(beam=[None, None], elapsed=[None, None])
    active = {1: [None, None], 2: [None, None]}
    train = {0: [None, None], 1: [None, None]}
    held_out = []

    def constrain(bounds, age, old):
        edge = 0 if old else 1
        if bounds[edge] is None:
            bounds[edge] = age[edge]
        else:
            bounds[edge] = (max if old else min)(bounds[edge], age[edge])

    for row in packet["rows"]:
        first = row["first"]
        for i, port in enumerate(first["ports"]):
            if not port:
                continue
            sample = first["reads"][i]
            sample["beam_age"] = edge_age(sample, first["edge"])
            sample["off_age"] = off_age(sample, first["store"])
            classes[row.get("kind", "compact"), i, sample["value"]] += 1
            if row.get("kind") == "stopped" and port == CURRENT:
                old = bool(sample["value"] & 0x3fe)
                constrain(limits["beam"], sample["beam_age"], old)
                constrain(limits["elapsed"], sample["off_age"], old)
                if first["age"] == STOP_AGES[-1]:
                    held_out.append((row["index"], row["window"], sample["beam_age"], old))
                else:
                    constrain(train[row["window"]], sample["beam_age"], old)
            if row.get("kind") == "running" and port == CURRENT:
                boundary = row["boundary"]
                old = sample["value"] & 0x3fe == 56 + 2 * (boundary - 1)
                constrain(active[boundary], sample["beam_age"], old)
        if "resume" in row:
            for name in ("prior", "resume", "late"):
                sample = row[name]["read"]
                if any(sample["stamp"]):
                    sample["beam_age"] = edge_age(sample, first["edge"])
    contradictions = []
    for index, window, (lo, hi), old in held_out:
        first, last = train[window]
        if first is not None and last is not None and (lo > last if old else hi < first):
            contradictions.append(index)
    return dict(cutoff=limits, active_edges=active,
                held_out=dict(training=train, count=len(held_out), contradictions=contradictions),
                values=[(*key, n) for key, n in sorted(classes.items())])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.input.read_bytes())
        packet["summary"] = summarize(packet)
        print(json.dumps(packet, indent=2))
        if args.check:
            expected = len(schedule(packet["profile"], packet["version"])) if packet["profile"] else 8 * len(PUB_DELAYS)
            if (packet["flags"] or packet["count"] != expected or any(r["flags"] for r in packet["rows"]) or
                    packet["mailbox"] and not passing_result(packet["mailbox"])):
                raise ValueError("The #1234 cartridge qualification failed")
    except (OSError, ValueError, IndexError, StructError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
