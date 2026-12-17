#!/usr/bin/env python3
"""Decode DSW3 taper masks and phase-matched Count differences."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

from check_rdp_triangle_pipeline import CUT, LANDMARKS, SAMPLE, delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s33I")
ROW = Struct(">401I")
HEAD = """
magic version count completed flags stride profiles per_visit command end color depth texture scan
sampler live pitch x y draws bytes mode_hi mode_lo phase age step control origin vi_width vsync h_start v_start x_scale y_scale
""".split()
META = """
visit profile observer flags reject order shapes command_hash color_hash z_hash pixels z_pixels guards
ri_before ri_after sp_before sp_after start end current status pending ack
""".split()
SHAPE = "top height width left count left_step right_step".split()
SPAN = "left right color depth color_qwords depth_qwords".split()
SINGLE, BLOCKED, INTERLEAVED = range(3)


def unpack_timing(r, raw, pos):
    r.update(zip(SAMPLE, raw[pos:pos + len(SAMPLE)], strict=True))
    pos += len(SAMPLE)
    r["aperture"] = interval(r["offer_lo"], r["offer_hi"], r["edge_lo"], r["edge_hi"])
    ends = ("irq",) if r["observer"] else LANDMARKS
    if r["seen"] > len(ends):
        raise ValueError("invalid depth landmark count")
    r["cuts"] = {}
    for cut in range(len(LANDMARKS)):
        d = dict(zip(CUT, raw[pos:pos + len(CUT)], strict=True))
        pos += len(CUT)
        if cut < r["seen"]:
            start = d["last_lo"] if d["last_hi"] else r["offer_lo"]
            d["interval"] = interval(start, d["first_hi"], r["offer_lo"], r["offer_hi"])
            d["left_censored"] = not d["last_hi"]
            r["cuts"][ends[cut]] = d
    return pos


def decode(data):
    if data.startswith(b"ASMB"):
        h, data = decode_mailbox(data)
        if (h["id"], h["parameter"], h["status"]) != (1548, 0, 0):
            raise ValueError("expected the #1548 thin-depth mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated DSW3 header")
    p = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"DSW3", 1, ROW.size):
        raise ValueError("unsupported DSW3 packet")
    n = p["per_visit"]
    if (n != 2 * p["profiles"] or p["count"] != 2 * n or p["completed"] > p["count"] or
            len(data) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("DSW3 count or packet size mismatch")
    p["magic"] = "DSW3"
    rows = p["rows"] = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = dict(zip(META, raw[:len(META)], strict=True))
        arm = min(i, p["count"] - 1 - i)
        if (r["visit"], r["profile"], r["observer"]) != (i // n, arm // 2, arm % 2):
            raise ValueError("DSW3 reciprocal profile or observer mismatch")
        if r["order"] not in (SINGLE, BLOCKED, INTERLEAVED) or r["shapes"] != 1 + (r["order"] != SINGLE):
            raise ValueError("DSW3 invalid footprint order")
        pos = unpack_timing(r, raw, len(META))
        shapes = r["geometry"] = []
        for which in range(2):
            g = dict(zip(SHAPE, raw[pos:pos + len(SHAPE)], strict=True))
            pos += len(SHAPE)
            if which >= r["shapes"]:
                continue
            if not 1 <= g["height"] <= 24:
                raise ValueError("DSW3 invalid footprint height")
            g["left_step"] = signed(g["left_step"], 0)
            g["right_step"] = signed(g["right_step"], 0)
            shapes.append(g)
        for which, g in enumerate(shapes):
            g["rows"] = unpack_spans(raw[pos + which * 24 * len(SPAN):], g)
        rows.append(r)
    return p


def unpack_spans(words, g):
    def quarter(step):
        return step // 4 if step >= 0 else -(-step // 4)
    spans = []
    for j in range(g["height"]):
        start = j * len(SPAN)
        s = dict(zip(SPAN, words[start:start + len(SPAN)], strict=True))
        left = s["left"] >> 16
        nominal_right = (s["right"] + 0xffff) >> 16
        right_max = max(s["right"], s["right"] + 3 * quarter(g["right_step"]))
        swept_right = (right_max + 0xffff) >> 16
        s["nominal_width_fixed"] = s["right"] - s["left"]
        s["nominal_words"] = (nominal_right + 3) // 4 - left // 4
        s["swept_words"] = (swept_right + 3) // 4 - left // 4
        s["observed_color_words"] = s["color_qwords"].bit_count()
        s["observed_depth_words"] = s["depth_qwords"].bit_count()
        spans.append(s)
    return spans


def check(p):
    if p["flags"] or p["completed"] != p["count"]:
        raise ValueError(f"DSW3 incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    for r in p["rows"]:
        if (r["flags"] or r["guards"] or r["start"] != p["command"] or r["end"] != p["end"] or
                r["current"] != p["end"] or r["pending"] & 0x20 == 0 or r["ack"] & 0x20 or
                r["sp_before"] != r["sp_after"]):
            raise ValueError("DSW3 per-visit witness failure")
        pixels = 0
        for g in r["geometry"]:
            for j, s in enumerate(g["rows"]):
                if (s["left"] != g["left"] + j * g["left_step"] or
                        s["right"] != g["left"] + (g["width"] << 16) + j * g["right_step"]):
                    raise ValueError("DSW3 edge record differs from the encoded slopes")
                left = s["left"] >> 16
                pixels += s["color"].bit_count()
                for plane in ("color", "depth"):
                    mask = 0
                    for i in range(s[plane].bit_length()):
                        if s[plane] & (1 << i):
                            mask |= 1 << ((left + i) // 4 - left // 4)
                    if mask != s[f"{plane}_qwords"]:
                        raise ValueError("DSW3 pixel and word masks disagree")
                if s["color"] != s["depth"] or bool(s["color"]) == bool(r["reject"]):
                    raise ValueError("DSW3 color and depth coverage differ")
        if pixels != r["pixels"] or pixels != r["z_pixels"] or bool(pixels) == bool(r["reject"]):
            raise ValueError("DSW3 settled coverage differs from the arm")


def geometry_key(r):
    g = r["geometry"][0]
    return g["width"], g["height"], g["left_step"] >> 16, (g["left"] >> 15) & 1, r["order"], r["reject"]


def compare(rows):
    index = {(r["visit"], r["observer"], *geometry_key(r)): r for r in rows if not r["flags"]}
    contrasts = {}
    for key, a in index.items():
        visit, obs, width, height, walk, half, order, reject = key
        options = {}
        timing = (visit, obs)
        if walk:
            options["walking_minus_stationary"] = (*timing, width, height, 0, half, order, reject)
        if half:
            options["half_shift_minus_aligned"] = (*timing, width, height, walk, 0, order, reject)
        if width == 16:
            options["wide_minus_thin"] = (*timing, 8, height, walk, half, order, reject)
        if height == 24:
            options["tall_minus_short"] = (*timing, width, 12, walk, half, order, reject)
        if reject:
            options["reject_minus_pass"] = (*timing, width, height, walk, half, order, 0)
        if order == INTERLEAVED:
            options["interleaved_minus_blocked"] = (*timing, width, height, walk, half, BLOCKED, reject)
        out = {}
        for name, other in options.items():
            b = index.get(other)
            if not b:
                continue
            overlap = shared(a["aperture"], b["aperture"]) if a["beam"] == b["beam"] else None
            out[name] = {
                "aperture": overlap, "same_ri": a["ri_before"] == b["ri_before"],
                "first_ri": [a["ri_before"], b["ri_before"]],
                "count": {k: delta(a["cuts"][k]["interval"], b["cuts"][k]["interval"])
                          for k in a["cuts"].keys() & b["cuts"].keys()},
                "left_censored": [k for k in sorted(a["cuts"].keys() & b["cuts"].keys())
                                  if a["cuts"][k]["left_censored"] or b["cuts"][k]["left_censored"]],
            }
        if out:
            contrasts["/".join(map(str, key))] = out
    return contrasts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check:
        check(p)
    p["contrasts"] = compare(p["rows"])
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
