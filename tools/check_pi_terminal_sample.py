#!/usr/bin/env python3
"""Decode PTM1 isolated PI terminal reads and their launch/return apertures."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_refresh_drain import RELEASE_LEADS
from check_rdp_triangle_pipeline import interval, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s21I")
ROW = Struct(">35I2i8I")
HEAD = """magic version stride expected complete flags profile elapsed
page_base destination lat pwd pgs rls origin offer_pc sample_pc
vi_control h_start current ri_before ri_after""".split()
FIELDS = """visit bank bytes lead port clocks flags clock_lead length clock_bank unused clock_age
prior_lo prior_hi prior_ri anchor_lo anchor_hi anchor_ri phase0 phase1 issue_lo issue_hi
sample_phase0 sample_phase1 return_next post_lo post_hi post_ri follow_lo follow_hi follow_ri
sample_lo sample_hi sample done edge_lo edge_hi cart dram status mi cause mismatches guards hash""".split()
PORTS = ("mi", "pi_status", "cause")
AGES = (2416, *range(2480, 2517), 2592)


def schedule(profile, version):
    if not profile:
        ages = (2416, 2492, 2499, 2511, 2592) if version == 2 else (2416, 2504, 2592)
        cells = [(128, 1664, port, clocks) for clocks in ages for port in range(3)]
    elif profile in (7, 8):
        cells = [(128, lead, port, clocks) for lead in RELEASE_LEADS for clocks in AGES for port in range(3)]
        cells += [(136, 1616, port, clocks) for clocks in (2560, 2896) for port in range(3)]
    else:
        raise ValueError("unknown PTM1 profile")
    banked = [(bank, *cell) for bank in (0, 1) for cell in cells]
    for visit in range(2 if profile else 1):
        reverse = bool(visit) ^ (profile == 8)
        yield from ((visit, *cell) for cell in (reversed(banked) if reverse else banked))


def decode_observation(r, origin):
    r["port"] = PORTS[r["port"]]
    if not r["done"]:
        return
    issue_lo, issue_hi = r["issue_lo"], r["issue_hi"]
    r["launch_from_bank"] = interval(issue_lo, issue_hi, r["anchor_lo"], r["anchor_hi"])
    r["sample_from_issue"] = interval(r["sample_lo"], r["sample_hi"], issue_lo, issue_hi)
    launch_half = signed(r["phase1"], r["phase0"]) - 1
    sample_half = signed(r["sample_phase1"], r["sample_phase0"]) - 1
    return_half = signed(r["return_next"], r["sample_hi"]) - 1
    r["open_cpu"] = 2 * signed(r["sample_lo"], issue_lo) + sample_half - launch_half
    r["close_cpu"] = 2 * signed(r["sample_hi"], issue_lo) + return_half - launch_half
    r["launch_phase"] = 2 * (((issue_lo - origin) & 0xffffffff) % 3) + launch_half
    r["set"] = bool(r["sample"] & {"mi": 0x10, "pi_status": 8, "cause": 0x400}[r["port"]])


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"]) not in ((2513, 7), (2513, 8), (2862, 0)) or mailbox["status"]:
            raise ValueError("expected a PTM1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PTM1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if p["magic"] != b"PTM1" or p["version"] not in (1, 2) or p["stride"] != ROW.size:
        raise ValueError("unexpected PTM1 layout")
    expected = list(schedule(p["profile"], p["version"]))
    if (p["expected"] != len(expected) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size
            or (mailbox and p["profile"] != mailbox["parameter"])):
        raise ValueError("incorrect PTM1 profile or size")
    rows = []
    for i, vals in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, vals, strict=True))
        if tuple(r[k] for k in ("visit", "bank", "bytes", "lead", "port", "clocks")) != expected[i]:
            raise ValueError(f"incorrect PTM1 schedule at row {i}")
        r["sequence"] = i
        decode_observation(r, p["origin"])
        rows.append(r)
    p.update(magic="PTM1", mailbox=mailbox, rows=rows)
    return p


def summarize(p):
    groups = defaultdict(list)
    for r in p["rows"]:
        if r["done"]:
            groups[r["bytes"], r["lead"], r["bank"], r["port"]].append(r)
    return [
        dict(bytes=size, lead=lead, bank=bank, port=port, samples=len(rows),
             last_clear=max((r["open_cpu"] for r in rows if not r["set"]), default=None),
             first_set=min((r["open_cpu"] for r in rows if r["set"]), default=None))
        for (size, lead, bank, port), rows in sorted(groups.items())
    ]


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["thresholds"] = summarize(p)
        if args.summary:
            del p["rows"]
        print(json.dumps(p))
        if args.check and (p["flags"] or p["complete"] != p["expected"] or
                           (p["mailbox"] and p["mailbox"]["result"][0] not in (1, 8))):
            raise ValueError(f"PTM1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
