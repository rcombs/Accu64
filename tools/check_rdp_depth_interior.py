#!/usr/bin/env python3
"""Decode DSW4 reciprocal interior-edge masks and timing differences."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

from check_rdp_thin_depth import HEAD, HEADER, unpack_timing
from check_rdp_triangle_pipeline import LANDMARKS, delta, shared, signed
from scope_mailbox import decode as decode_mailbox

ROW = Struct(">272I")
META = """
visit profile observer flags reject command_hash color_hash z_hash pixels z_pixels guards
ri_before ri_after sp_before sp_after start end current status pending ack
""".split()
GEOMETRY = "width midpoint mirror major_step upper_step lower_x lower_step".split()
SPAN = "left right origin color depth color_qwords depth_qwords".split()
ROWS = 24
PROFILES = tuple((width, midpoint, walk, mirror, reject)
                 for width, midpoint in ((8, 12), (16, 12), (8, 4))
                 for mirror in range(2) for walk in (0, 0x8000) for reject in range(2))


def decode(data):
    if data.startswith(b"ASMB"):
        h, data = decode_mailbox(data)
        if (h["id"], h["parameter"], h["status"]) != (1550, 0, 0):
            raise ValueError("expected the #1550 depth-interior mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated DSW4 header")
    p = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"DSW4", 1, ROW.size):
        raise ValueError("unsupported DSW4 packet")
    n = p["per_visit"]
    if (p["profiles"] != len(PROFILES) or n != 2 * p["profiles"] or p["count"] != 2 * n or
            p["completed"] > p["count"] or len(data) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("DSW4 count or packet size mismatch")
    p["magic"] = "DSW4"
    rows = p["rows"] = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = dict(zip(META, raw[:len(META)], strict=True))
        arm = min(i, p["count"] - 1 - i)
        if (r["visit"], r["profile"], r["observer"]) != (i // n, arm // 2, arm % 2):
            raise ValueError("DSW4 reciprocal profile or observer mismatch")
        pos = unpack_timing(r, raw, len(META))
        g = r["geometry"] = dict(zip(GEOMETRY, raw[pos:pos + len(GEOMETRY)], strict=True))
        pos += len(GEOMETRY)
        for name in GEOMETRY[3:]:
            g[name] = signed(g[name], 0)
        spans = r["spans"] = []
        for j in range(ROWS):
            s = dict(zip(SPAN, raw[pos:pos + len(SPAN)], strict=True))
            pos += len(SPAN)
            s["row"] = j
            s["segment"] = "upper" if j < g["midpoint"] else "lower"
            s["nominal_width_fixed"] = signed(s["right"], s["left"])
            s["observed_color_words"] = s["color_qwords"].bit_count()
            s["observed_depth_words"] = s["depth_qwords"].bit_count()
            spans.append(s)
        r["nominal_area_pixels"] = g["width"] * ROWS // 2
        r["word_counts"] = {}
        for plane in ("color", "depth"):
            counts = [s[f"observed_{plane}_words"] for s in spans]
            r["word_counts"][plane] = {
                "upper": sum(counts[:g["midpoint"]]), "lower": sum(counts[g["midpoint"]:]),
                "total": sum(counts), "peak": max(counts),
            }
        rows.append(r)
    return p


def edges(p, g, j):
    x = p["x"] << 16
    major = x + j * g["major_step"]
    if j < g["midpoint"]:
        step = g["upper_step"]
        minor = x + j * step
    else:
        step = g["lower_step"]
        minor = g["lower_x"] + (j - g["midpoint"]) * step
    last_major = major + 3 * (g["major_step"] // 4)
    last_minor = minor + 3 * (step // 4)
    if g["mirror"]:
        return minor, major, min(minor, last_minor) >> 16
    return major, minor, min(major, last_major) >> 16


def key(r):
    g = r["geometry"]
    return g["width"], g["midpoint"], abs(g["major_step"]), g["mirror"], r["reject"]


def check(p):
    if p["flags"] or p["completed"] != p["count"]:
        raise ValueError(f"DSW4 incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    for r in p["rows"]:
        if (r["flags"] or r["guards"] or r["start"] != p["command"] or r["end"] != p["end"] or
                r["current"] != p["end"] or r["pending"] & 0x20 == 0 or r["ack"] & 0x20 or
                r["sp_before"] != r["sp_after"] or len(r["cuts"]) != (1 if r["observer"] else len(LANDMARKS))):
            raise ValueError("DSW4 per-visit witness failure")
        if key(r) != PROFILES[r["profile"]]:
            raise ValueError("DSW4 geometry does not match the requested profile")
        g = r["geometry"]
        direction = -1 if g["mirror"] else 1
        width = g["width"] << 16
        peak = (p["x"] << 16) + g["midpoint"] * g["major_step"] + direction * width
        if (g["major_step"] != direction * abs(g["major_step"]) or g["lower_x"] != peak or
                g["upper_step"] != g["major_step"] + direction * (width // (8 * g["midpoint"]) * 8) or
                g["lower_step"] != g["major_step"] - direction * (width // (8 * (ROWS - g["midpoint"])) * 8)):
            raise ValueError("DSW4 incorrect piecewise edge")
        pixels = 0
        for j, span in enumerate(r["spans"]):
            if (span["left"], span["right"], span["origin"]) != edges(p, g, j):
                raise ValueError("DSW4 retained edge differs from the encoded slopes")
            pixels += span["color"].bit_count()
            if span["color"] != span["depth"] or (r["reject"] and span["color"]):
                raise ValueError("DSW4 color and depth coverage differ")
            mask = 0
            for lane in range(span["color"].bit_length()):
                if span["color"] & (1 << lane):
                    mask |= 1 << ((span["origin"] + lane) // 4 - span["origin"] // 4)
            if mask != span["color_qwords"] or mask != span["depth_qwords"]:
                raise ValueError("DSW4 pixel and word masks disagree")
        if pixels != r["pixels"] or pixels != r["z_pixels"] or bool(pixels) == bool(r["reject"]):
            raise ValueError("DSW4 settled coverage differs from the arm")


def compare(rows):
    index = {(r["visit"], r["observer"], *key(r)): r for r in rows if not r["flags"]}
    result = {}
    for k, a in index.items():
        visit, obs, width, mid, walk, mirror, reject = k
        peer = {}
        if walk:
            peer["walk_minus_vertical"] = (width, mid, 0, mirror, reject)
        if mirror:
            peer["mirrored_minus_original"] = (width, mid, walk, 0, reject)
        if width == 16:
            peer["wide_minus_narrow"] = (8, mid, walk, mirror, reject)
        if mid == 4:
            peer["early_minus_middle_peak"] = (width, 12, walk, mirror, reject)
        if reject:
            peer["reject_minus_pass"] = (width, mid, walk, mirror, 0)
        comparisons = {}
        for name, profile in peer.items():
            b = index.get((visit, obs, *profile))
            if b is None:
                continue
            cuts = a["cuts"].keys() & b["cuts"].keys()
            comparisons[name] = {
                "aperture": shared(a["aperture"], b["aperture"]) if a["beam"] == b["beam"] else None,
                "ri_before": [a["ri_before"], b["ri_before"]], "ri_after": [a["ri_after"], b["ri_after"]],
                "count": {cut: delta(a["cuts"][cut]["interval"], b["cuts"][cut]["interval"])
                          for cut in sorted(cuts)},
                "left_censored": [cut for cut in sorted(cuts)
                                  if a["cuts"][cut]["left_censored"] or b["cuts"][cut]["left_censored"]],
                "coverage_delta": {plane: {metric: a["word_counts"][plane][metric] - b["word_counts"][plane][metric]
                                           for metric in ("total", "peak")}
                                   for plane in ("color", "depth")},
            }
        if comparisons:
            result["/".join(map(str, k))] = comparisons
    return result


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
