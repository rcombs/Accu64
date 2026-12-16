#!/usr/bin/env python3
"""Decode DSW2 moving-span widths, touched qwords and paired timing intervals."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

from check_rdp_triangle_pipeline import CUT, LANDMARKS, SAMPLE, delta, interval, shared
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s33I")
ROW = Struct(">294I")
FIELDS = """
magic version count completed flags stride profiles per_visit command end color depth texture scan
sampler live pitch x y draws bytes mode_hi mode_lo phase age step control origin vi_width vsync
h_start v_start x_scale y_scale
""".split()
META = """
visit profile observer flags width height shift advance history taper command_hash color_hash z_hash
pixels z_pixels guards ri_before ri_after sp_before sp_after start end current status pending ack
""".split()
SPAN = "left right color depth color_qwords depth_qwords".split()
PASS, REJECT, MIXED = range(3)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (1545, 0, 0):
            raise ValueError("expected a #1545 DSW2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated DSW2 header")
    p = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"DSW2", 1, ROW.size):
        raise ValueError("unsupported DSW2 packet format")
    if (p["count"] != 2 * p["per_visit"] or p["per_visit"] != 2 * p["profiles"]
            or p["completed"] > p["count"] or len(raw) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("invalid DSW2 reciprocal count or size")
    p["magic"] = "DSW2"
    p["rows"] = rows = []
    for i, vals in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(META, vals[:len(META)], strict=True))
        arm = min(i, p["count"] - 1 - i)
        if (row["profile"], row["observer"], row["visit"]) != (arm // 2, arm % 2, i // p["per_visit"]):
            raise ValueError("DSW2 reciprocal profile, observer, or visit mismatch")
        at = len(META)
        row.update(zip(SAMPLE, vals[at:at + len(SAMPLE)], strict=True))
        at += len(SAMPLE)
        row["aperture"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["cuts"] = {}
        if row["seen"] > (1 if row["observer"] else len(LANDMARKS)):
            raise ValueError("DSW2 invalid landmark count")
        for cut in range(len(LANDMARKS)):
            d = dict(zip(CUT, vals[at:at + len(CUT)], strict=True))
            at += len(CUT)
            if cut < row["seen"]:
                name = "irq" if row["observer"] else LANDMARKS[cut]
                d["interval"] = interval(d["last_lo"] or row["offer_lo"], d["first_hi"],
                                         row["offer_lo"], row["offer_hi"])
                d["left_censored"] = not d["last_hi"]
                row["cuts"][name] = d
        row["spans"] = []
        for j in range(row["height"]):
            span = dict(zip(SPAN, vals[at:at + len(SPAN)], strict=True))
            at += len(SPAN)
            left, right = span["left"], span["right"]
            # Constant-width bands have integral ends. The fractional taper
            # retains its encoded line and its separately measured pixel mask.
            nominal_width = ((right + 0xffff) >> 16) - left if right else 0
            span["nominal_pixels"] = nominal_width
            span["nominal_qwords"] = (left % 4 + nominal_width + 3) // 4 if nominal_width > 0 else 0
            span["swept_pixels"] = nominal_width + (3 * row["advance"] + 3) // 4
            span["swept_qwords"] = (left % 4 + span["swept_pixels"] + 3) // 4 if nominal_width > 0 else 0
            span["observed_color_qwords"] = span["color_qwords"].bit_count()
            span["observed_depth_qwords"] = span["depth_qwords"].bit_count()
            row["spans"].append(span)
        rows.append(row)
    return p


def check(p):
    if p["flags"] or p["completed"] != p["count"]:
        raise ValueError(f"DSW2 incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    for r in p["rows"]:
        if (r["flags"] or r["guards"] or r["pending"] & 0x20 == 0 or r["ack"] & 0x20
                or r["current"] != p["end"] or r["sp_before"] != r["sp_after"]):
            raise ValueError("DSW2 per-visit witness failure")
        for span in r["spans"]:
            for plane in ("color", "depth"):
                lanes = range(span[plane].bit_length())
                n = {((span["left"] + k) // 4) - span["left"] // 4
                     for k in lanes if span[plane] & (1 << k)}
                if sum(1 << x for x in n) != span[f"{plane}_qwords"]:
                    raise ValueError("DSW2 pixel and qword masks disagree")


def compare(rows):
    index = {(r["visit"], r["observer"], r["width"], r["height"], r["shift"], r["advance"], r["history"], r["taper"]): r
             for r in rows if not r["flags"]}

    def difference(a, b):
        common = shared(a["aperture"], b["aperture"]) if a["beam"] == b["beam"] else None
        time = {k: delta(a["cuts"][k]["interval"], b["cuts"][k]["interval"])
                for k in a["cuts"].keys() & b["cuts"].keys()}
        return dict(aperture=common, count=time, same_ri=a["ri_before"] == b["ri_before"])

    contrasts = {}
    for key, a in index.items():
        visit, observer, width, height, shift, advance, history, taper = key
        prefix = (visit, observer, width, height)
        k = "/".join(map(str, key))
        choices = {}
        if advance:
            choices["moving_minus_stationary"] = (*prefix, shift, 0, history, taper)
        if shift:
            choices["shifted_minus_aligned"] = (*prefix, 0, advance, history, taper)
        if width == 16 and not taper:
            choices["16_minus_12"] = (visit, observer, 12, height, shift, advance, history, taper)
        if history == REJECT:
            choices["reject_minus_pass"] = (*prefix, shift, advance, PASS, taper)
        if history == MIXED:
            choices["mixed_minus_pass"] = (*prefix, shift, advance, PASS, taper)
        if height == 32 and not taper:
            choices["32_minus_20_rows"] = (visit, observer, width, 20, shift, advance, history, taper)
        if taper and history == PASS:
            choices["taper_minus_band"] = (*prefix, shift, advance, history, 0)
        out = {name: difference(a, index[b]) for name, b in choices.items() if b in index}
        unshifted = index.get((*prefix, 0, 0, history, taper))
        shifted = index.get((*prefix, 1, 0, history, taper))
        if advance and unshifted and shifted:
            common = shared(a["aperture"], unshifted["aperture"], shifted["aperture"])
            beam = a["beam"] == unshifted["beam"] == shifted["beam"]
            narrow, wide = width // 4, width // 4 + 1
            for geometry in ("nominal", "swept"):
                words = [s[f"{geometry}_qwords"] for s in a["spans"]]
                if any(count not in (narrow, wide) for count in words):
                    continue
                n, aligned, straddling = len(words), words.count(narrow), words.count(wide)
                weighted = {}
                for endpoint in a["cuts"].keys() & unshifted["cuts"].keys() & shifted["cuts"].keys():
                    u = unshifted["cuts"][endpoint]["interval"]
                    v = shifted["cuts"][endpoint]["interval"]
                    num_lo = aligned * u[0] + straddling * v[0]
                    num_hi = aligned * u[1] + straddling * v[1]
                    expected = [num_lo // n, -(-num_hi // n)]
                    weighted[endpoint] = delta(a["cuts"][endpoint]["interval"], expected)
                out[f"moving_minus_{geometry}_row_weighted_stationary"] = {
                    "aperture": common if beam else None, "narrow_rows": aligned,
                    "wide_rows": straddling, "count": weighted,
                }
        if out:
            contrasts[k] = out
    return contrasts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.raw.read_bytes())
    if args.check:
        check(p)
    p["contrasts"] = compare(p["rows"])
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
