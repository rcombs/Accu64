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
         "stopped", "running", "enable-first", "enable-late", "rapid", "rapid-control-first")
STOP_AGES = (64, 448, 960, 1456)
CUTS = (-160, -64, -56, -48, -40, -32, -24, -16, -8, 0, 64, 160)
SCOUT_CUTS = (-160, -64, -24, -8, 0, 8, 24, 64, 160)
PUB_DELAYS = (0, 64, 112, 144, 256, 1024, 1824, 2304, 4096)
CURRENT = 0xa4400010
COMPACT_ABORT = (1 << 0) | (1 << 3)  # Missing start or wrap.
RAPID_CUT = -352
LONG_RAPID_CUT = -416
RAPID_TAPS = Struct(">14I")
COMPACT_RESTART = Struct(SCOPE_ROW.format + "14I")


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
        plan.extend((kind, age, boundary, cut) for kind in range(5, KINDS.index("rapid"))
                    for boundary in (1, 2) for cut in cuts)
        if version >= 3:
            cut = LONG_RAPID_CUT if version >= 4 and profile >= 3 else RAPID_CUT
            plan.append((KINDS.index("rapid"), age, 1, cut))
        if version >= 4:
            plan.append((KINDS.index("rapid-control-first"), age, 1, cut))
    windows = (0, 1)
    if profile % 2 == 0:
        windows = (1, 0)
        plan.reverse()
    return [(window, *cell) for window in windows for cell in plan]


def scope_visit(w, i, origin, planned):
    kind, window, bad, boundary, cut = w[:5]
    begin_run = begin(w[5:37])
    cut = difference(cut, 0)
    if (window, kind, begin_run["age"], boundary, cut) != planned:
        raise ValueError(f"Unexpected visit schedule at row {i}")
    return dict(index=i, kind=KINDS[kind], window=window, flags=bad, boundary=boundary, cut=cut,
                first=begin_run, prior=follow(w[37:51], origin), resume=follow(w[51:65], origin),
                late=follow(w[65:79], origin))


def rapid_taps(words, origin):
    return dict(middle=read(words[:7], origin), second=read(words[7:], origin))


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
    if (version not in (1, 2, 3, 4) or (not compact and (magic != b"VPS1" or profile not in (1, 2, 3, 4))) or
            stride != row_struct.size or
            horizontal != (2047 if profile < 3 else 3093) or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected #1234 packet layout")
    plan = None if compact else schedule(profile, version)
    expected = 8 * len(PUB_DELAYS) if compact else len(plan)
    if count > expected:
        raise ValueError("Unexpected #1234 visit count")
    body_end = HEADER.size + stride * count
    trailer = raw[body_end:]
    footer_size = (2 * COMPACT_RESTART.size if compact else
                   sum(KINDS[kind].startswith("rapid") for _, kind, _, _, _ in plan) * RAPID_TAPS.size)
    if len(raw) != body_end + (footer_size if version >= 3 and count == expected else 0):
        raise ValueError("Unexpected #1234 capture size")
    rows = []
    for i, w in enumerate(row_struct.iter_unpack(raw[HEADER.size:body_end])):
        if compact:
            row = dict(index=i, flags=w[0], off_write=w[1], on_write=w[2], delay=PUB_DELAYS[i % len(PUB_DELAYS)],
                       window=i // (4 * len(PUB_DELAYS)), points=[point(w[k:k + 3]) for k in range(3, 12, 3)],
                       edges=[[point(w[k:k + 3]), point(w[k + 3:k + 6])] for k in range(12, 48, 6)],
                       first=begin(w[48:]))
        else:
            row = scope_visit(w, i, origin, plan[i])
        rows.append(row)
    rapid = []
    if trailer and compact:
        for window, w in enumerate(COMPACT_RESTART.iter_unpack(trailer)):
            # The last first-wrap trial may abort before its rapid visit
            # even when all of the original VPD1 records are present.
            if window == 1 and rows[-1]["flags"] & COMPACT_ABORT:
                break
            planned = (window, KINDS.index("rapid"), STOP_AGES[2 * window], 1, RAPID_CUT)
            row = scope_visit(w, window, origin, planned)
            row["rapid"] = rapid_taps(w[79:], origin)
            rapid.append(row)
    elif trailer:
        rapid = [r for r in rows if r["kind"].startswith("rapid")]
        for row, w in zip(rapid, RAPID_TAPS.iter_unpack(trailer), strict=True):
            row["rapid"] = rapid_taps(w, origin)
    return dict(magic=magic.decode(), version=version, profile=profile, count=count, flags=flags, elapsed=elapsed,
                origin=origin, horizontal=horizontal, pcs=dict(code=code, off=off, first=first, on=on),
                saved=video[:14], armed=[video[14:28], video[28:42]], restored=video[42:],
                mailbox=mailbox, rows=rows, rapid=rapid)


def edge_age(observed, edge):
    return [difference(observed["stamp"][2], edge[1]["hi"]), difference(observed["stamp"][3], edge[0]["lo"])]


def off_age(observed, store):
    return [difference(observed["stamp"][2], store["close"]), difference(observed["stamp"][3], store["stamp"][2])]


def restart_summary(packet):
    """Project resolved restart reads against stopped-only observations."""
    cutoff = {}
    for window in (0, 1):
        if packet["profile"]:
            controls = [edge_age(r["first"]["reads"][0], r["first"]["edge"]) +
                        [r["first"]["reads"][0]["value"] & 0x3fe]
                        for r in packet["rows"] if r["window"] == window and not r["flags"] and
                        r["kind"] == "stopped" and r["boundary"] == 1 and r["first"]["age"] != STOP_AGES[-1]]
            cutoff[window] = [max((lo for lo, _, value in controls if value == 56), default=None),
                              min((hi for _, hi, value in controls if value == 0), default=None)]
        elif packet["rapid"]:
            row = packet["rows"][window * 4 * len(PUB_DELAYS) + len(PUB_DELAYS) - 1]
            beam, expiry = row["edges"][:2]
            cutoff[window] = [difference(expiry[0]["lo"], beam[1]["hi"]),
                              difference(expiry[1]["hi"], beam[0]["lo"])]
    classes = Counter()
    contradictions = []

    def classify(row, name, where, value, *, expect_before=56):
        lo, hi = where
        start, end = cutoff[row["window"]]
        side = "before" if start is not None and hi < start else "after" if end is not None and lo > end else "unresolved"
        classes[row["kind"], row["boundary"], name, side, value] += 1
        if (side == "before" and value != expect_before) or (side == "after" and value != 0):
            contradictions.append((row["index"], name))
        return side

    for row in packet["rows"]:
        if row.get("kind") not in ("enable-first", "enable-late"):
            continue
        sample = row["resume"]["read"]
        age = edge_age(sample, row["first"]["edge"])
        classify(row, "resume", age, sample["value"] & 0x3fe)

    rapid = []
    for row in packet["rapid"]:
        first = row["first"]
        bounds = cutoff[row["window"]]
        samples = {k: row[k]["read"] for k in ("prior", "resume", "late")}
        samples.update(row["rapid"])
        ages = {k: edge_age(s, first["edge"]) for k, s in samples.items()}
        for name in ("prior", "resume", "second", "late"):
            if name == "resume" and row["kind"] == "rapid-control-first":
                if samples[name]["value"] != 2:
                    contradictions.append((row["index"], "control-first"))
                continue
            expect_before = 0 if name == "second" and packet["version"] >= 4 else 56
            classify(row, name, ages[name], samples[name]["value"] & 0x3fe, expect_before=expect_before)
        values = {k: s["value"] for k, s in samples.items()}
        missing_guard = (None in bounds or ages["second"][1] >= bounds[0] - 32 or
                         ages["late"][0] <= bounds[1] + 32 or ages["prior"][1] >= bounds[0] - 32)
        control = values["resume"] if row["kind"] == "rapid-control-first" else values["middle"]
        if missing_guard or control != 2:
            contradictions.append((row["index"], "guard" if missing_guard else "control"))
        rapid.append(dict(index=row["index"], kind=row["kind"], window=row["window"], placement=first["age"],
                          beam_age=ages, values=values, enable_close=row["resume"]["store"]["close"]))
    return dict(cutoff=cutoff, classes=[(*key, count) for key, count in sorted(classes.items())],
                contradictions=contradictions, rapid=rapid)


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
                restarts=restart_summary(packet),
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
            if (packet["flags"] or packet["count"] != expected or
                    any(r["flags"] for r in packet["rows"] + packet["rapid"]) or
                    packet["version"] >= 3 and packet["summary"]["restarts"]["contradictions"] or
                    packet["mailbox"] and not passing_result(packet["mailbox"])):
                raise ValueError("The #1234 cartridge qualification failed")
    except (OSError, ValueError, IndexError, StructError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
