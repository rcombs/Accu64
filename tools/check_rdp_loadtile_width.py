#!/usr/bin/env python3
"""Decode the 4-bit LoadTile, draw burst, and fresh START probe."""
import argparse
import json
from pathlib import Path
import struct

SIZE = 7604
MAGIC = 0x4c543431
VARIANTS = ("legal-front", "legal-back", "four-front", "four-back")
WINDOWS = ("prefix", "extended", "successor")
EVENTS = ("end-visible", "past-load", "past-burst", "terminal-current", "raw-dp")
FIELDS = ("lo", "hi", "start", "end", "current", "status", "mi", "clock",
          "buffer_busy", "pipe_busy", "tmem")
COLORS = ("prefix", "burst", "tail", "successor", "outside", "guards")
SENTINEL = 0x18c718c7
RED, GREEN, BLUE, YELLOW = 0xf801f801, 0x07c107c1, 0x003f003f, 0xffc1ffc1


def difference(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def state(raw, offset, origin):
    data = dict(zip(FIELDS, struct.unpack_from(">11I", raw, offset), strict=True))
    if data["hi"] == 0:
        return None
    if data["lo"] > data["hi"]:
        raise ValueError("Reversed Count bracket")
    data["absolute_count"] = [(origin + data[k]) & 0xffffffff for k in ("lo", "hi")]
    return data


def window(raw, at, origin):
    lo, hi, kept, changes = struct.unpack_from(">4I", raw, at)
    if lo > hi or not 0 <= kept <= min(48, changes):
        raise ValueError("Invalid END store or history bounds")
    offer = [lo, hi]
    events = {}
    for i, name in enumerate(EVENTS):
        entry = at + 16 + i * 48
        moment = state(raw, entry + 4, origin)
        if moment:
            previous, = struct.unpack_from(">I", raw, entry)
            if previous > moment["hi"]:
                raise ValueError(f"Invalid first observation for {name}")
            moment["bracket"] = [previous, moment["hi"]]
            moment["after_offer"] = difference(moment["bracket"], offer)
        events[name] = moment
    history = [state(raw, at + 344 + 44 * i, origin) for i in range(kept)]
    return dict(offer=offer, events=events, first=state(raw, at + 256, origin),
                settled=state(raw, at + 300, origin), history=history, changes=changes)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    head = struct.unpack_from(">30I", raw)
    magic, version, ready, failed, case, tv, completed, origin = head[:8]
    if (magic, version, ready) != (MAGIC, 1, 1) or case >= 4 or completed > 3:
        raise ValueError(f"Unexpected LoadTile header: {head[:8]}")
    addresses = dict(zip(("list", "prefix_end", "load", "burst_end", "list_end", "next",
                          "next_end", "texture", "framebuffer"), head[8:17], strict=True))
    entry = dict(zip(("sp", "dp", "mi", "ai_status", "ai_len", "pi", "si"),
                     head[17:24], strict=True))
    old_ack, next_ack, source_mismatches, width, repeats, hold = head[24:30]
    windows = {name: window(raw, 236 + i * 2456, origin) for i, name in enumerate(WINDOWS)}
    for i, name in enumerate(WINDOWS):
        windows[name]["pixels"] = dict(zip(COLORS, struct.unpack_from(">6I", raw, 164 + i * 24), strict=True))
    return dict(variant=VARIANTS[case], texel_bits=4 if case & 2 else 16, width=width,
                texels=[4, 4], burst_repeats=repeats, hold=hold, tv=tv, failed=failed,
                completed=completed, origin=origin, addresses=addresses, entry=entry,
                before=state(raw, 120, origin), old_ack=old_ack, next_ack=next_ack,
                source_mismatches=source_mismatches, windows=windows)


def summarize(result):
    ranges = {}
    for name, w in result["windows"].items():
        end, irq = (w["events"][k] for k in ("terminal-current", "raw-dp"))
        s = w["settled"]
        base = result["addresses"]["next" if name == "successor" else "list"]
        ranges[name] = dict(events={k: (e["after_offer"] if e else None)
                                   for k, e in w["events"].items()},
                            terminal_to_irq=difference(irq["bracket"], end["bracket"]) if irq and end else None,
                            settled=dict(start=s["start"], end=s["end"], current=s["current"],
                                         status=s["status"], mi=s["mi"]) if s else None,
                            cursor_from_offer=s["current"] - base if s else None,
                            pixels=w["pixels"], changes=w["changes"])
    return dict(variant=result["variant"], failed=result["failed"], completed=result["completed"],
                addresses=result["addresses"], ranges=ranges)


def check(result):
    if (result["failed"] or result["completed"] != 3 or result["tv"] != 1
            or (result["width"], result["burst_repeats"], result["hold"]) != (64, 48, 3750000)):
        raise ValueError(f"Guest failure {result['failed']:#x}, completed {result['completed']} of 3")
    a = result["addresses"]
    if (a["list"] & 7 or a["next"] & 7 or a["texture"] & 7 or a["prefix_end"] - a["list"] != 48
            or a["list_end"] - a["list"] != 928 or a["next_end"] - a["next"] != 56):
        raise ValueError("Unexpected list geometry")
    if result["source_mismatches"] or (result["old_ack"] | result["next_ack"]) & 0x20:
        raise ValueError("Source or ACK witness failed")
    for w in result["windows"].values():
        if w["pixels"]["guards"] or w["pixels"]["outside"] != SENTINEL:
            raise ValueError("Frame guards failed")
    prefix, main, next_ = (result["windows"][name] for name in WINDOWS)
    if prefix["events"]["raw-dp"] or not prefix["events"]["terminal-current"]:
        raise ValueError("The prefix must drain with MI.DP clear")
    for w, name, start, end in ((main, "extended", a["list"], a["list_end"]),
                                 (next_, "successor", a["next"], a["next_end"])):
        if not w["events"]["end-visible"] or not w["events"]["terminal-current"]:
            raise ValueError(f"The {name} range failed to reach END")
        if not w["events"]["raw-dp"]:
            raise ValueError(f"The {name} range completed without a raw DP interrupt")
        settled = w["settled"]
        if ((settled["start"], settled["end"], settled["current"]) != (start, end, end)
                or settled["status"] & 0x742 or not settled["mi"] & 0x20):
            raise ValueError(f"Wrong settled state for the {name} range")
    if (not main["events"]["past-load"] or not main["events"]["past-burst"]
            or main["pixels"]["prefix"] != RED or main["pixels"]["burst"] != GREEN
            or main["pixels"]["tail"] != BLUE or main["pixels"]["successor"] != SENTINEL
            or next_["pixels"]["successor"] != YELLOW):
        raise ValueError("A LoadTile, burst, or successor marker failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="check the qualified fixture witnesses")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.check:
            check(result)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(result) if args.summary else result, indent=2))


if __name__ == "__main__":
    main()
