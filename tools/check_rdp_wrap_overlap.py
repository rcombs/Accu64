#!/usr/bin/env python3
"""Decode #4014 SWR1 and compare the reciprocal RDP apertures."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

ID = 4014
HEADER = Struct(">16I")
PAIR = Struct(">7iI")
ROW = Struct(">130I6i")
MARKERS = ("short_offer", "short_return", "long_pre", "long_post")
WINDOWS = ("end_to_current", "end_to_dp", "current_to_dp")
SAMPLES = ("scratch", "first", "busy_first", "busy_tail", "current", "raw_dp", "terminal")
FIELDS = "lo hi status dpc current mi dram0 local dram1 len status_after beam".split()


def span(start, end):
    def difference(a, b):
        return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000

    return difference(end[0], start[1]), difference(end[1], start[0])


def contrast(active, deferred):
    return active[0] - deferred[1], active[1] - deferred[0]


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, ID, "SWR1"):
            raise ValueError("Expected an SWR1 mailbox")
    if len(raw) < HEADER.size + 2 * PAIR.size:
        raise ValueError("Truncated SWR1 header")
    h = HEADER.unpack_from(raw)
    if h[:2] != (0x53575231, 1) or h[2] not in (0, 1, 2) or h[4] != ROW.size:
        raise ValueError("Invalid SWR1 header")
    profile, complete, size, flags = h[2:6]
    expected = 4 if profile else 2
    if complete > expected or (complete != expected and not flags):
        raise ValueError("Invalid SWR1 visit count")
    start = HEADER.size + 2 * PAIR.size
    if len(raw) != start + complete * size:
        raise ValueError("Invalid SWR1 packet length")
    pairs = [
        dict(delta=dict(zip(WINDOWS, (p[0:2], p[2:4], p[4:6]), strict=True)), release_skew=p[6], flags=p[7])
        for p in PAIR.iter_unpack(raw[HEADER.size:start])
    ]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[start:])):
        mode, error, ri_before, ri_after = w[:4]
        if mode != (i ^ (i // 2) ^ (profile == 2)) & 1:
            raise ValueError(f"Invalid SWR1 traversal at visit {i}")
        samples = {key: dict(zip(FIELDS, w[k:k + 12], strict=True))
                   for key, k in zip(SAMPLES, range(32, 116, 12), strict=True)}
        edge = dict(zip(MARKERS, (w[k:k + 2] for k in range(14, 22, 2)), strict=True))
        windows = dict(zip(WINDOWS, (w[k:k + 2] for k in range(130, 136, 2)), strict=True))
        rows.append(dict(
            deferred=bool(mode), flags=error, ri_before=ri_before, ri_after=ri_after,
            beam_edge=w[4:6], end=w[6:8], release=w[8:10], beam=w[10], entry_mi=w[11],
            gate=w[12:14], markers=edge, busy_clear=w[22:24], current=w[24:26], irq=w[26:28],
            events=w[28], samples=samples, ack=w[116:118], ack_before=w[118], ack_after=w[119],
            pc=w[120], wr_len=w[121], dma_full=w[122], dma_busy=w[123], short_tag=w[124],
            row_hash=w[125], row_errors=w[126], color_hash=w[127], depth_hash=w[128], guards=w[129],
            windows=windows,
        ))
    return dict(profile=profile, complete=complete, flags=flags, short_source=h[6], long_source=h[7],
                long_end=h[8], start=h[9], end=h[10], observer=h[11], vi_mode=h[12], hstart=h[13],
                ai=h[14], elapsed=h[15], pairs=pairs[:complete // 2], rows=rows)


def check(data):
    if data["flags"]:
        raise ValueError(f"SWR1 guest failure {data['flags']:#x}")
    for r in data["rows"]:
        expected = dict(end_to_current=span(r["end"], r["current"]), end_to_dp=span(r["end"], r["irq"]),
                        current_to_dp=span(r["current"], r["irq"]))
        if r["flags"] or r["windows"] != expected:
            raise ValueError("SWR1 per-arm window mismatch")
    for i, pair in enumerate(data["pairs"]):
        active, deferred = sorted(data["rows"][i * 2:i * 2 + 2], key=lambda row: row["deferred"])
        actual = {key: contrast(active["windows"][key], deferred["windows"][key]) for key in WINDOWS}
        if pair["flags"] or pair["delta"] != actual:
            raise ValueError(f"SWR1 pair {i} contrast mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.check:
        check(data)
    if args.json:
        print(json.dumps(data))
        return
    print(f"SWR1 selector {data['profile']}, {data['complete']} visits, flags {data['flags']:#x}")
    for i, r in enumerate(data["rows"]):
        print(i, "deferred" if r["deferred"] else "overlap", r["windows"], f"flags {r['flags']:#x}")
    for i, p in enumerate(data["pairs"]):
        print(f"pair {i} overlap minus deferred (Count)", p["delta"], "release skew", p["release_skew"])


if __name__ == "__main__":
    main()
