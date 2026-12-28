#!/usr/bin/env python3
"""Decode PFC1 opcode-fetch, branch-delay and cached data-read cursor samples."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct, unpack_from

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">44I")
ROW = Struct(">24I")
TAP_ROW = Struct(">30I")
HEADER_FIELDS = """magic version stride expected complete flags elapsed profile qualified
rom rom_stride cached runner jump final_read source_word age vi_control h_start v_start ri_before
mask_before mask_after cart_signature usb_status hw_revision firmware fw_revision
dom1_lat dom1_pwd dom1_pgs dom1_rls dom2_lat dom2_pwd dom2_pgs dom2_rls
after_dom1_lat after_dom1_pwd after_dom1_pgs after_dom1_rls after_dom2_lat after_dom2_pwd after_dom2_pgs after_dom2_rls""".split()
ROW_FIELDS = """visit arm reference flags entry phase source ri_lo ri_hi ri
before before_status before_mi count0 count1 opening cursor data marker final final_status repeat final_mi complete""".split()
UNCACHED_ROM = 0xB0000000
PHYSICAL_MASK = 0x1FFFFFFF
PHASES = 6
ARMS = ("nop", "early", "before-jr", "jr-delay", "branch-nop", "branch-delay", "cached-nop", "cached-cart-lw")
OFFSETS = (None, 24, 52, 60, None, 44, 52, 52)
CACHED = 6
SENTINEL, MARKER = 0x6E47, 0x51C3
TAPS = ((1, 1, 0), (1, 6, 20), (1, 7, 28), (5, 5, 0), (5, 8, 36), (5, 9, 60))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2515, 0, "PFC1"):
            raise ValueError("expected the #2515 PFC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PFC1 header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    rows = p["expected"]
    timing = p["version"] >= 2
    taps = p["profile"] == 2
    layout = TAP_ROW if timing else ROW
    header_size = HEADER.size + (4 if p["version"] >= 3 else 0)
    if ((p["magic"], p["stride"], rows) != (0x50464331, layout.size, 2 * len(TAPS if taps else ARMS) * PHASES)
            or p["version"] not in (1, 2, 3, 4) or p["profile"] not in (0, 1, 2)
            or taps and not timing or p["complete"] > rows
            or len(raw) != header_size + p["complete"] * layout.size
            or mailbox is not None and mailbox["parameter"] != p["profile"]):
        raise ValueError("incorrect PFC1 layout or schedule")
    p["mailbox"] = mailbox
    if p["version"] >= 3:
        p["phase_origin"], = unpack_from(">I", raw, HEADER.size)
    p["rows"] = samples = []
    cart = UNCACHED_ROM + p["rom"]
    for i, values in enumerate(layout.iter_unpack(raw[header_size:])):
        r = dict(zip(ROW_FIELDS, values[:24], strict=True))
        visit, step = divmod(i, rows // 2)
        reverse = bool(visit ^ (p["profile"] == 1))
        plan, phase = divmod(rows // 2 - step - 1 if reverse else step, PHASES)
        arm, block, tap = TAPS[plan] if taps else (plan, plan, 0)
        entry = p["cached"] if arm >= CACHED else cart + block * p["rom_stride"]
        offset = OFFSETS[arm]
        referent = cart if arm >= CACHED else entry + (60 if offset is None else offset)
        if (r["visit"], r["arm"], r["phase"], r["entry"], r["reference"], r["source"]) != (
                visit, arm, phase, entry, referent & PHYSICAL_MASK, cart):
            raise ValueError(f"incorrect PFC1 row {i}")
        r.update(sequence=i, name=ARMS[arm], reverse=reverse,
                 probe_pc=None if offset is None else entry + offset)
        if r["complete"]:
            if timing:
                stamp, close, close_mid, close_last, offset_tap, clocks = values[24:]
                opening_half = ((r["count1"] - r["count0"]) & 0xffffffff) - 1
                lower = 2 * ((stamp - r["opening"]) & 0xffffffff) - opening_half if tap else None
                if offset_tap != tap:
                    raise ValueError(f"wrong timing tap at PFC1 row {i}")
                r.update(tap=tap, close=(close, close_mid, close_last), cycles=clocks, count_half=opening_half,
                         tap_cycles=(lower, lower + 1) if lower is not None else None)
                if taps and (p["version"] >= 4 or p["version"] == 3 and p["qualified"]):
                    r["rcp_phase"] = (2 * (((r["opening"] - p["phase_origin"]) & 0xffffffff) % 3)
                                      + opening_half)
            r["ri_age"] = [(r["opening"] - r[k]) & 0xFFFFFFFF for k in ("ri_hi", "ri_lo")]
            for k in ("before", "cursor", "final", "repeat"):
                r[f"{k}_offset"] = (r[k] & PHYSICAL_MASK) - r["reference"] if k != "cursor" or offset is not None else None
        samples.append(r)
    return p


def check(p):
    if p["complete"] != p["expected"] or p["flags"] or (p["rom"] & 0x1FF) or p["rom_stride"] != 0xA00:
        failures = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PFC1 incomplete or failing, header flags {p['flags']:#x}, rows {failures[:20]}")
    for r in p["rows"]:
        want = p["source_word"] if r["arm"] == CACHED + 1 else SENTINEL
        if (r["flags"] or r["complete"] != 1 or r["data"] != want or r["marker"] != MARKER
                or r["final"] != r["repeat"] or r["before_status"] != r["final_status"] or r["final_status"] & 7
                or (r["before_mi"] ^ r["final_mi"]) & 0x10
                or r["probe_pc"] is None and r["cursor"] != SENTINEL):
            raise ValueError(f"inconsistent PFC1 witnesses in row {r['sequence']}")
        if p["version"] >= 4:
            if p["profile"] == 2 and not p["phase_origin"]:
                raise ValueError("missing PFC1 DPC phase origin")
            phase = r.get("rcp_phase", 2 * (r["opening"] % 3) + r["count_half"])
            lo, hi = r["ri_age"]
            if (r["count_half"] not in (0, 1) or (r["opening"] - r["count0"]) & 0xffffffff != 4
                    or phase != r["phase"] or r["ri"] & 0x30000 != 0x30000
                    or not p["age"] <= lo <= p["age"] + 96 or not 0 <= hi - lo <= 128):
                raise ValueError(f"incorrect PFC1 sampled phase or BANK aperture in row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for file in args.packets:
        p = decode(file.read_bytes())
        if args.check:
            check(p)
        if args.json:
            print(json.dumps(p))
        else:
            print(f"{file}: {p['complete']}/{p['expected']}, flags {p['flags']:#x}, qualified {p['qualified']}")
            groups = defaultdict(list)
            for r in p["rows"]:
                if r["complete"]:
                    groups[r["name"], r.get("tap", 0)].append(r)
            for (name, tap), rows in groups.items():
                observed = {key: sorted({r[key] for r in rows}) for key in ("cursor_offset", "final_offset", "final_status")}
                if p["profile"] == 2:
                    name = f"{name} tap +{tap}" if tap else f"{name} no tap"
                    observed["cycles"] = sorted({r["cycles"] for r in rows})
                    if tap:
                        observed["tap_cycles"] = sorted({r["tap_cycles"] for r in rows})
                print(f"  {name} {observed}")


if __name__ == "__main__":
    main()
