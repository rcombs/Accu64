#!/usr/bin/env python3
"""Decode PDI1 first-transfer prefixes and compare actual VI and RI openings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import FIELDS, ORIGINS, WINDOWS, common, separation
from check_pi_delivery_train import HEADER_FIELDS, decode_arm, interval, signed, subtract
from scope_mailbox import decode as decode_mailbox

TEST_ID = 2451
PARAMETER = 3
MAGIC = 0x50444931
HEADER = Struct(">45I")
ROW = Struct(">202I")
PREFIXES = (22, 23, 24, 32)
SKEWS = (-24, -12, 0, 12, 24)
LADDER = (*range(1, 13), 16, 21)
LATE_SKEWS = (36, 48, 60, 72, 84)
RI_FIELDS = ("lo", "hi", "before", "after", "beam")


def schedule(version):
    cells = []
    for window in range(2):
        choices = [(n, 0) for n in (LADDER if version == 2 else range(1, 22))]
        skews = SKEWS[::2] if window else SKEWS
        choices += [(n, skew) for n in PREFIXES for skew in skews]
        if version == 2:
            choices += [(n, skew) for n in (23, 32) for skew in LATE_SKEWS]
        cells.extend((placement, window, buffers, skew)
                     for buffers, skew in choices for placement in range(2))
    return [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST_ID, PARAMETER, 0):
            raise ValueError("expected a #2451 parameter-3 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PDI1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_FIELDS, h[:19], strict=True))
    visits = schedule(p["version"])
    if ((p["magic"], p["full"], p["stride"]) != (MAGIC, PARAMETER, ROW.size) or p["version"] not in (1, 2)
            or p["expected"] != len(visits) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("invalid PDI1 packet size or version")
    p.update(mailbox=mailbox, domain=h[19:23], vi=h[23:37], origins=h[41:43], screen_hashes=h[43:45],
             grade=dict(zip(("kind", "value", "lower", "upper"), (signed(v) for v in h[37:41]), strict=True)),
             rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, w[:16], strict=True))
        a = decode_arm(w[16:186])
        if (a["visit"], r["placement"], r["window"], w[200], signed(w[201])) != visits[i] or a["mode"]:
            raise ValueError(f"unexpected PDI1 visit at row {i}")
        r.update(sequence=i, train=a, fall=dict(zip(RI_FIELDS, w[186:191], strict=True)),
                 rise=dict(zip(RI_FIELDS, w[191:196], strict=True)),
                 post=dict(zip(("lo", "hi", "word", "beam"), w[196:200], strict=True)),
                 buffers=w[200], skew=signed(w[201]))
        if a["complete"] == 1 and not a["flags"]:
            b = a["blocks"][0]
            issue = (b["issue_lo"], b["issue_hi"])
            vi = (a["edge_lo"], a["edge_hi"])
            ri = (r["rise"]["lo"], r["rise"]["hi"])
            r.update(open_vi=interval(*issue, *vi), open_ri=interval(*issue, *ri),
                     ri_to_vi=interval(*vi, *ri), beam=(b["beam_before"] & 0x3fe, b["beam_after"] & 0x3fe),
                     duration=interval(b["raw_lo"], b["raw_hi"], *issue),
                     setup_dwell=interval(*issue, r["setup_lo"], r["setup_hi"]),
                     neutral_dwell=interval(r["setup_lo"], r["setup_hi"], r["neutral_lo"], r["neutral_hi"]))
        p["rows"].append(r)
    return p


def compare(test, control):
    rows = (test, control)
    if not all("duration" in r for r in rows):
        return None
    phase = {name: common([r[name] for r in rows]) for name in ("open_vi", "open_ri", "ri_to_vi")}
    dwell_gap = max(separation([r[name] for r in rows]) for name in ("setup_dwell", "neutral_dwell"))
    same_beam = test["beam"] == control["beam"]
    same_bank = test["rise"]["after"] == control["rise"]["after"]
    vi_match = same_beam and dwell_gap <= 32 and phase["open_vi"] is not None
    ri_match = vi_match and same_bank and all(value is not None for value in phase.values())
    return dict(rows=[r["sequence"] for r in rows], phase=phase, dwell_gap=dwell_gap,
                same_beam=same_beam, same_bank=same_bank, vi_match=vi_match, ri_match=ri_match,
                duration=[r["duration"] for r in rows],
                delta=subtract(test["duration"], control["duration"]) if vi_match else None)


def comparisons(packet):
    index = {(r["train"]["visit"], r["placement"], r["window"], r["buffers"], r["skew"]): r
             for r in packet["rows"]}
    results = {"near_minus_far": [], "passing_minus_empty": [], "adjacent_prefix": []}
    for (visit, placement, window, buffers, skew), row in index.items():
        partners = (("near_minus_far", (visit, 1, window, buffers, skew) if not placement else None),
                    ("passing_minus_empty", (visit, placement, 1, buffers, skew) if not window else None),
                    ("adjacent_prefix", (visit, placement, window, buffers - 1, skew)))
        for name, key in partners:
            if key not in index:
                continue
            pair = compare(row, index[key])
            if pair:
                results[name].append(dict(visit=visit, placement=placement, window=window,
                                          buffers=buffers, skew=skew, **pair))
    return results


def check(p):
    if p["flags"] or p["complete"] != p["expected"] or any(r["train"]["flags"] for r in p["rows"]):
        raise ValueError(f"PDI1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}")
    if (p["origins"] != ORIGINS or p["domain"] != (0x40, 0x12, 7, 3) or p["dest"] != 0x1E8800
            or p["source"] % 512 != 384 or p["screen_hashes"][0] != p["screen_hashes"][1]):
        raise ValueError("unexpected PDI1 origin, destination or domain")
    for r in p["rows"]:
        a = r["train"]
        if (a["complete"] != 1 or a["source"] != p["source"] or a["blocks"][0]["bytes"] != r["buffers"] * 128
                or r["beam"] != (208, 208) or r["origin_before"] != ORIGINS[r["placement"]]
                or r["vertical_before"] != WINDOWS[r["window"]] or r["origin_before"] != r["origin_after"]
                or r["vertical_before"] != r["vertical_after"]):
            raise ValueError(f"incorrect PDI1 visit {r['sequence']}")
    g = p["grade"]
    if g["kind"] != 8 or not g["lower"] <= g["value"] <= g["upper"]:
        raise ValueError(f"PDI1 timing grade {g}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete and passing scope")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        print(json.dumps(dict(**p, comparisons=comparisons(p))))
        if args.check:
            check(p)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
