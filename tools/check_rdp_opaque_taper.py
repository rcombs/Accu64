#!/usr/bin/env python3
"""Decode split-plane tapered depth masks and independent DPC observations."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

from check_rdp_triangle_pipeline import CUT, SAMPLE, interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s29I")
ROW = Struct(">268I")
HEAD = """
magic version stride profile count completed flags elapsed command color depth texture scan sampler live
pitch x y mode_hi phase age step control origin vi_width vsync h_start v_start x_scale y_scale
""".split()
META = """
visit treatment mode observer flags height draws depth command_hash color_hash depth_hash pixels z_pixels guards
ri_before ri_after sp_before sp_after start end current status pending ack
""".split()
SPAN = "coverage passing color depth pass_words color_words depth_words".split()


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2484, 0, "OTP1"):
            raise ValueError("Expected the #2484 opaque-taper mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated OTP1 header")
    packet = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    if ((packet["magic"], packet["version"], packet["stride"]) != (b"OTP1", 1, ROW.size) or
            packet["completed"] > packet["count"] or len(data) != HEADER.size + packet["completed"] * ROW.size):
        raise ValueError("Unexpected OTP1 packet size")
    if mailbox and mailbox["parameter"] != packet["profile"]:
        raise ValueError("OTP1 profile differs from mailbox selection")
    packet["magic"] = "OTP1"
    rows = packet["rows"] = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        pos = len(META)
        row = dict(zip(META, words[:pos], strict=True))
        row.update(zip(SAMPLE, words[pos:pos + len(SAMPLE)], strict=True))
        pos += len(SAMPLE)
        labels = ("irq",) if row["observer"] else ("intake", "terminal")
        if row["seen"] > len(labels) or row["height"] not in (0, 12, 24) or row["draws"] not in (1, 16):
            raise ValueError("Unexpected OTP1 workload or observation")
        row["aperture"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["cuts"] = {}
        for index in range(6):
            cut = dict(zip(CUT, words[pos:pos + len(CUT)], strict=True))
            pos += len(CUT)
            if index < row["seen"]:
                low = cut["last_lo"] if cut["last_hi"] else row["offer_lo"]
                cut["interval"] = [max(0, i) for i in interval(low, cut["first_hi"], row["offer_lo"], row["offer_hi"])]
                cut["left_censored"] = not cut["last_hi"]
                row["cuts"][labels[index]] = cut
        row["spans"] = [
            dict(zip(SPAN, words[start:start + len(SPAN)], strict=True))
            for start in range(pos, pos + row["height"] * len(SPAN), len(SPAN))
        ]
        row["expected_pixels"] = sum(span["passing"].bit_count() for span in row["spans"])
        row["geometry_pixels"] = sum(span["coverage"].bit_count() for span in row["spans"])
        row["passing_words"] = sum(span["pass_words"].bit_count() for span in row["spans"])
        rows.append(row)
    return packet


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def contrasts(packet):
    index = {(r["visit"], r["observer"], r["mode"], r["height"], r["draws"], r["depth"]): r
             for r in packet["rows"] if not r["flags"]}
    for key, row in index.items():
        visit, obs, mode, height, draws, depth = key
        if depth == 3:
            continue
        candidates = {
            "mode minus reference": [index.get((visit, obs, 0x00442478, height, draws, depth))] if mode == 0x00552078 else [],
            "draws minus no-ops": [index.get((visit, obs, mode, 0, draws, 3))],
            "tall minus short": [index.get((visit, obs, mode, 12, draws, depth))] if height == 24 else [],
            "added rows minus byte-corrected short": [
                index.get((visit, obs, mode, 12, draws, depth)),
                index.get((visit, obs, mode, 12, draws, depth)),
                index.get((visit, obs, mode, 0, draws, 3)),
            ] if height == 24 and draws == 16 and depth == 0 and obs else [],
            "train minus single, controlling for bytes": [
                index.get((visit, obs, mode, height, 1, depth)),
                index.get((visit, obs, mode, 0, 16, 3)),
                index.get((visit, obs, mode, 0, 1, 3)),
            ] if draws == 16 else [],
            "mixed minus pass": [index.get((visit, obs, mode, height, draws, 0))] if depth == 2 else [],
            "reject minus pass": [index.get((visit, obs, mode, height, draws, 0))] if depth == 1 else [],
        }
        for label, peers in candidates.items():
            if not peers or not all(peers):
                continue
            matched = shared(row["aperture"], *(peer["aperture"] for peer in peers))
            for cut, sample in row["cuts"].items():
                other = [peer["cuts"][cut]["interval"] for peer in peers]
                diff = subtract(sample["interval"], other[0])
                if len(peers) == 3:
                    diff = subtract(diff, subtract(other[1], other[2]))
                units = None
                if label == "tall minus short":
                    units = dict(count=12 * draws, name="additional row")
                if label == "train minus single, controlling for bytes":
                    units = dict(count=15, name="additional triangle")
                yield dict(visit=visit, mode=mode, height=height, draws=draws, depth=depth, cut=cut,
                           label=label, phase=matched, interval=diff, units=units)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true", help="include all raw cuts and surface masks")
    parser.add_argument("--contrasts", action="store_true", help="print paired timing intervals and their phase overlap")
    args = parser.parse_args()
    for path in args.packet:
        p = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(packet=str(path), **p, contrasts=list(contrasts(p)))))
            continue
        print(f"{path}: {p['completed']}/{p['count']} flags={p['flags']:#x} elapsed={p['elapsed']/46875:.2f} ms")
        if args.contrasts:
            for c in contrasts(p):
                lo, hi = c["interval"]
                line = (f"  {c['mode']:08x} {c['height']:2}x{c['draws']:2} depth={c['depth']} "
                        f"visit={c['visit']} {c['cut']} {c['label']} [{lo}, {hi}] Count")
                if c["units"]:
                    count, unit = c["units"]["count"], c["units"]["name"]
                    line += f" [{lo / count:.2f}, {hi / count:.2f}] Count per {unit}"
                print(line, f"phase={c['phase']}")
            continue
        for r in p["rows"]:
            if r["flags"] or not r["visit"]:
                timing = {name: cut["interval"] for name, cut in r["cuts"].items()}
                print(f"  {r['mode']:08x} {r['height']:2}x{r['draws']:2} depth={r['depth']} "
                      f"flags={r['flags']:#x} pixels={r['pixels']}/{r['expected_pixels']} "
                      f"words={r['passing_words']} {timing}")


if __name__ == "__main__":
    main()
