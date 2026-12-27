#!/usr/bin/env python3
"""Decode #4013 SWD2 short-to-wrap DMA with a live or drained RDP list."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
VISIT = Struct(">136I")
ID = 4013
START, END = 0x270000, 0x272EB0
SOURCE, ROWS, WIDTH, STRIDE = 0x400000, 256, 4096, 8184
MARKS = ("short_issue", "short_return", "long_pre", "long_post")
SAMPLE = ("lo hi status dpc current mi dram0 local dram1 len status_after beam").split()


def difference(a, b):
    """Signed Count or payload difference, including a single Count rollover."""
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def subtract(before, after):
    if before is None or after is None:
        return None
    return [difference(after[0], before[1]), difference(after[1], before[0])]


def bracket(words):
    return list(words) if words[1] else None


def position(address):
    row, col = divmod(address - SOURCE, STRIDE)
    if 0 <= row < ROWS and col <= WIDTH and not col & 7:
        return row * WIDTH + col
    return None


def sample(words, release):
    if not any(words):
        return None
    s = dict(zip(SAMPLE, words, strict=True))
    s["elapsed_from_release"] = subtract(release, words[:2])
    status, current, mi = s["dpc"], s["current"], s["mi"]
    if START <= current < END and status & 0x100 and not mi & 0x20:
        s.update(owner="unread", unread_bytes=END - current)
    elif current == END and status & 0x60 and not mi & 0x20:
        s["owner"] = "raster-tail"
    elif current == END and not status & 0x760:
        s["owner"] = "dp-pending" if mi & 0x20 else "drained"
    else:
        s["owner"] = "transition"
    a, b = map(position, (s["dram0"], s["dram1"]))
    if (a is not None and b is not None and a <= b and s["status"] & s["status_after"] & 4
            and 0 <= s["local"] < WIDTH and not s["local"] & 7
            and ((s["local"] - a) & 0xFFF) <= b - a):
        s["payload"] = [a, b]
    return s


def slope(a, b):
    if (not a or not b or "payload" not in a or "payload" not in b or
            a["owner"] == "transition" or a["owner"] != b["owner"]):
        return None
    dt = subtract((a["lo"], a["hi"]), (b["lo"], b["hi"]))
    db = subtract(a["payload"], b["payload"])
    if dt[0] <= 0 or db[0] < 0:
        return None
    return dict(owner=a["owner"], Count=dt, bytes=db,
                bytes_per_Count=[db[0] / dt[1], db[1] / dt[0]])


def visit(words):
    mode, flags = words[:2]
    spans = ("beam_edge", "end_offer", "release", "old_end", "old_ack",
             "terminal_current", "raw_dp", "final_ack")
    r = {name: bracket(words[i:i+2]) for i, name in zip((*range(2, 8, 2), *range(10, 20, 2)), spans)}
    r.update(mode=mode, flags=flags, beam=words[8], before_mi=words[9])
    fields = ("old_mi old_echo final_mi final_echo pc wr_len dma_full dma_busy short_tag row_hash "
              "row_errors color_hash depth_hash guards ri_before ri_after").split()
    r.update(zip(fields, words[20:36], strict=True))
    r["marker_status"] = dict(zip(MARKS, words[36:40], strict=True))
    r["markers"] = {k: bracket(words[i:i+2]) for i, k in zip(range(40, 48, 2), MARKS)}
    r.update(first_busy=bracket(words[48:50]), busy_clear=bracket(words[50:52]))
    cuts = [sample(words[i:i+12], r["release"]) for i in range(52, 136, 12)]
    r.update(cuts=cuts[:3], busy_sample=cuts[3], busy_tail=cuts[4], idle_sample=cuts[5], terminal=cuts[6])
    m = r["markers"]
    offer = [m["long_pre"][0], m["long_post"][1]] if m["long_pre"] and m["long_post"] else None
    r["long_offer"] = offer
    r["intervals"] = dict(
        release_to_short=subtract(r["release"], m["short_issue"]),
        short_issue_to_return=subtract(m["short_issue"], m["short_return"]),
        short_return_to_long_offer=subtract(m["short_return"], offer),
        release_to_long_offer=subtract(r["release"], offer),
        long_offer_to_busy=subtract(offer, r["first_busy"]),
        busy_to_clear=subtract(r["first_busy"], r["busy_clear"]),
        terminal_from_end=subtract(r["end_offer"] or r["old_end"], r["terminal_current"]),
        raw_dp_from_end=subtract(r["end_offer"] or r["old_end"], r["raw_dp"]),
    )
    if mode & 2:
        r["slopes"] = [slope(cuts[0], cuts[1]), slope(cuts[1], cuts[2])]
    return r


def contrasts(rows):
    for start in range(0, len(rows), 4):
        arms = {r["mode"]: r for r in rows[start:start + 4]}
        for mode in (0, 2):
            if mode not in arms or mode + 1 not in arms:
                continue
            drained, live = arms[mode], arms[mode + 1]
            record = dict(visit=start // 4, quiet=bool(mode), flags=(drained["flags"], live["flags"]),
                          Count={k: subtract(drained["intervals"][k], live["intervals"][k])
                                 for k in drained["intervals"]},
                          release_skew=subtract(subtract(drained["beam_edge"], drained["release"]),
                                                subtract(live["beam_edge"], live["release"])))
            if mode:
                record["payload"] = [subtract(a.get("payload"), b.get("payload")) if a and b else None
                                     for a, b in zip(drained["cuts"], live["cuts"], strict=True)]
                record["rate"] = [[b["bytes_per_Count"][0] - a["bytes_per_Count"][1],
                                   b["bytes_per_Count"][1] - a["bytes_per_Count"][0]] if a and b else None
                                  for a, b in zip(drained["slopes"], live["slopes"], strict=True)]
            yield record


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "SWD2"):
            raise ValueError("Expected #4013 SWD2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWD2 header")
    keys = ("magic version profile complete stride flags short_source long_source long_end start end observer "
            "vi_mode hstart ai elapsed").split()
    p = dict(zip(keys, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["stride"], p["start"], p["end"]) !=
            (0x53574432, 1, VISIT.size, START, END) or p["profile"] not in (0, 1, 2) or
            p["complete"] > (8 if p["profile"] else 4) or
            len(raw) != HEADER.size + p["complete"] * VISIT.size or
            (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("Unexpected SWD2 layout or selection")
    rows = [visit(w) for w in VISIT.iter_unpack(raw[HEADER.size:])]
    for i, r in enumerate(rows):
        mode = i % 4
        if (i // 4 == 0) == (p["profile"] == 2):
            mode = 3 - mode
        if r["mode"] != mode:
            raise ValueError(f"Unexpected reciprocal visit {i}")
    p.update(mailbox=mailbox, rows=rows, live_minus_drained=list(contrasts(rows)))
    return p


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps(p, indent=2))
    failed = p["complete"] != (8 if p["profile"] else 4) or p["flags"] or any(r["flags"] for r in p["rows"])
    if p["mailbox"]:
        kind, value, lower, upper = p["mailbox"]["result"]
        failed |= kind not in (3, 8) or not lower <= value <= upper
    return bool(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
