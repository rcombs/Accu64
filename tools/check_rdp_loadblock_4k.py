#!/usr/bin/env python3
"""Decode the width-one LoadBlock timing and full-TMEM COPY holdout."""
import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x4c423431
SIZE = 18896
PROFILES = ((2048, 256), (4096, 128), (4096, 256))
PLACEMENTS = ("aligned", "crossing")
ARMS = ("sync", "load")
PHASES = ("prime", "timed", "copy")
EDGES = ("accepted-end", "current-at-end", "raw-dp")
COUNTERS = ("clock", "buffer_busy", "pipe_busy", "tmem")
STATES = ("start", "end", "current", "status", "mi", "ack", "sp", "hstart")
# Rounded bands include variation from both cold boots.
TIMING_BANDS = {2048: {"current-at-end": (4100, 5100), "raw-dp": (10100, 11200)},
                4096: {"current-at-end": (8650, 9550), "raw-dp": (20300, 21500)}}


def difference(later, earlier):
    if later is None or earlier is None:
        return None
    return [later[0] - earlier[1], later[1] - earlier[0]]


def envelope(intervals):
    intervals = [value for value in intervals if value is not None]
    return [min(v[0] for v in intervals), max(v[1] for v in intervals)] if intervals else None


def phase(raw, offset):
    origin, low, high, end, *data = struct.unpack_from(">26I", raw, offset)
    if not high:
        return None
    if low > high:
        raise ValueError("END offer bracket is reversed")
    offer = [low, high]
    events = {}
    for i, name in enumerate(EDGES):
        lo, hi = data[2 * i:2 * i + 2]
        if hi and lo > hi:
            raise ValueError(f"Reversed {name} bracket")
        events[name] = (dict(stamps=[(origin + lo) & 0xffffffff, (origin + hi) & 0xffffffff],
                             from_end_offer=difference([lo, hi], offer)) if hi else None)
    return dict(end=end, offer=[(origin + t) & 0xffffffff for t in offer], event=events,
                terminal_to_dp=difference(data[4:6], data[2:4]) if data[3] and data[5] else None,
                settled=dict(zip(STATES, data[6:14], strict=True)),
                before=dict(zip(COUNTERS, data[14:18], strict=True)),
                after=dict(zip(COUNTERS, data[18:22], strict=True)))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    header = struct.unpack_from(">20I", raw)
    magic, version, ready, failed, completed, tv, passes, repeats, *data = header
    if (magic, version, ready, passes, repeats) != (MAGIC, 1, 1, 4, 16) or completed > 48:
        raise ValueError("Invalid LoadBlock header")
    addresses = dict(zip(("sources", "commands", "seed", "frame"), data[:4], strict=True))
    entry = dict(zip(("sp", "dp", "mi", "pi", "si", "ai_status", "ai_length"), data[5:], strict=True))
    trials = []
    for slot in range(48):
        offset = 80 + slot * 392
        nums = struct.unpack_from(">12I", raw, offset)
        sequence, length, dxt, source, op_hi, op_lo, stages, error, checksum, bad, guards, src_bad = nums
        if not sequence:
            continue
        visit, position = divmod(slot, 12)
        geom, arm = divmod(position, 2)
        profile, placement = divmod(geom, 2)
        phases = {name: phase(raw, offset + 48 + i * 104) for i, name in enumerate(PHASES)}
        trials.append(dict(pass_=visit, sequence=sequence, bytes=length, dxt=dxt,
                           profile=profile, placement=PLACEMENTS[placement], arm=ARMS[arm],
                           source=source, block=[op_hi, op_lo], stages=stages, failed=error,
                           pixel_hash=checksum, bad_pixels=bad, bad_guards=guards, bad_source=src_bad,
                           witness=list(struct.unpack_from(">8I", raw, offset + 360)), phases=phases))
    if len(trials) != completed:
        raise ValueError("Trial count differs from the populated slots")
    return dict(failed=failed, completed=completed, tv=tv, addresses=addresses, entry=entry, trials=trials)


def tag(i, loaded):
    return (0xa001 | (((i * 293 + 17) & 2047) << 1)) if loaded else (0x2001 | (i << 1))


def expected_readback(r):
    loaded = r["bytes"] // 2 if r["arm"] == "load" else 0
    value = 2166136261
    for i in range(2048):
        value = ((value ^ tag(i, i < loaded)) * 16777619) & 0xffffffff
    cols = 8192 // r["dxt"]
    rows = 2048 // cols
    witness = [tag(row * cols + col, row * cols + col < loaded)
               for row in (0, 1, rows // 2, rows - 1) for col in (0, cols - 1)]
    return value, witness


def check_readback_and_phases(r, key, command_base):
    if r["stages"] != 3 or any(r[k] for k in ("failed", "bad_pixels", "bad_guards", "bad_source")):
        raise ValueError(f"Texture, guard or phase failure: {key}")
    if (r["pixel_hash"], r["witness"]) != expected_readback(r):
        raise ValueError(f"Full TMEM readback mismatch: {key}")
    for name, length in zip(PHASES, (56, 376, 72), strict=True):
        p = r["phases"][name]
        end = command_base + length
        if not p or not all(p["event"].values()):
            raise ValueError(f"Unobserved {name} edge: {key}")
        s = p["settled"]
        if ((s["start"], s["end"], s["current"], p["end"]) != (command_base, end, end, end)
                or s["status"] & 0x742 or s["sp"] & 0xd != 1 or s["hstart"]
                or not s["mi"] & 0x20 or s["ack"] & 0x20):
            raise ValueError(f"Wrong {name} terminal state: {key}")


def check(result):
    if result["failed"] or result["completed"] != 48 or result["tv"] != 1:
        raise ValueError(f"Guest failure {result['failed']:#x}; completed {result['completed']} of 48")
    a = result["addresses"]
    if a["sources"] & 2047:
        raise ValueError("Source arena lost its 2 KiB alignment")
    for r in result["trials"]:
        key = (r["bytes"], r["dxt"], r["placement"], r["arm"])
        length, dxt = PROFILES[r["profile"]]
        shifted = r["placement"] == "crossing"
        load = r["arm"] == "load"
        group = r["profile"] * 2 + shifted
        visit = r["pass_"]
        order = (5 - group if visit & 1 else group) * 2 + (load ^ (visit & 1))
        command = [0xf3000000, 0x07000000 | ((length // 2 - 1) << 12) | dxt] if load else [0, 0]
        if ((r["bytes"], r["dxt"]) != (length, dxt) or r["sequence"] != visit * 12 + order + 1
                or r["source"] != a["sources"] + 2048 + (0x7c8 if shifted else 0) or r["block"] != command):
            raise ValueError(f"Wrong LoadBlock geometry or order: {key}")
        check_readback_and_phases(r, key, a["commands"])


def timed(r, event):
    p = r["phases"]["timed"]
    sample = p["event"][event] if p else None
    return sample["from_end_offer"] if sample else None


def summarize(result):
    groups = {}
    indexed = {(r["pass_"], r["profile"], r["placement"], r["arm"]): r for r in result["trials"]}
    for index, (length, dxt) in enumerate(PROFILES):
        for placement in PLACEMENTS:
            data = {arm: [indexed.get((i, index, placement, arm)) for i in range(4)] for arm in ARMS}
            paired = {event: envelope(difference(timed(b, event), timed(a, event))
                                       for a, b in zip(data["sync"], data["load"], strict=True) if a and b)
                      for event in EDGES}
            groups[f"{length}-dxt{dxt}-{placement}"] = {
                "arms": {
                    arm: dict(absolute={event: envelope(timed(r, event) for r in rows if r)
                                        for event in EDGES},
                              tmem=[(r["phases"]["timed"]["after"]["tmem"] -
                                     r["phases"]["timed"]["before"]["tmem"]) & 0xffffffff
                                    for r in rows if r and r["phases"]["timed"]],
                              pixel_hashes=sorted({r["pixel_hash"] for r in rows if r}))
                    for arm, rows in data.items()
                },
                "load_minus_sync": paired,
            }
    contrasts = {}
    for index, (length, dxt) in enumerate(PROFILES):
        contrasts[f"{length}-dxt{dxt} crossing-minus-aligned"] = {
            event: envelope(difference(timed(indexed[i, index, "crossing", "load"], event),
                                       timed(indexed[i, index, "aligned", "load"], event))
                            for i in range(4) if all((i, index, p, "load") in indexed for p in PLACEMENTS))
            for event in EDGES
        }
    for placement in PLACEMENTS:
        for label, bigger, smaller in (("4k-minus-2k-at-dxt256", 2, 0), ("dxt256-minus-dxt128-at-4k", 2, 1)):
            contrasts[f"{label} {placement}"] = {
                event: envelope(difference(timed(indexed[i, bigger, placement, "load"], event),
                                           timed(indexed[i, smaller, placement, "load"], event))
                                for i in range(4)
                                if all((i, profile, placement, "load") in indexed for profile in (bigger, smaller)))
                for event in EDGES
            }
    return dict(failed=result["failed"], completed=result["completed"], addresses=result["addresses"],
                groups=groups, load_contrasts=contrasts)


def check_timing(result):
    indexed = {(r["pass_"], r["profile"], r["placement"], r["arm"]): r for r in result["trials"]}
    for pair, load in indexed.items():
        if load["arm"] == "sync":
            continue
        control = indexed[pair[:3] + ("sync",)]
        for event, (lo, hi) in TIMING_BANDS[load["bytes"]].items():
            delta = difference(timed(load, event), timed(control, event))
            if delta[1] < lo or delta[0] > hi:
                raise ValueError(f"{load['bytes']} bytes, DXT {load['dxt']}, {load['placement']}, "
                                 f"{event}: signed LoadBlock cost {delta} misses [{lo}, {hi}]")



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require the full COPY and DPC guards")
    parser.add_argument("--check-timing", action="store_true", help="also check matched Count contrasts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            check(data)
        if args.check_timing:
            check_timing(data)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
