#!/usr/bin/env python3
"""Decode single-load manual RDRAM scope RMW1 and compare lanes and apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_mode_manual import FIELDS, quiet

REGISTER = (0, 0x20, 0x24, 0x21, 0x25, 0x23, 0x37)
NAMES = ("sham", "LB", "LBU", "LH", "LHU", "LW", "LD")
SIZES = (0, 1, 1, 2, 2, 4, 8)
SIGNED = (1, 3, 5)
PATTERN = (0xAAAA5555, 0x5555AAAA)
FULL = tuple((kind, off) for kind in range(len(NAMES))
             for off in (range(0, 8, SIZES[kind]) if kind else (0,)))
PEER = ((0, 0), (1, 1), (2, 1), (1, 5), (2, 5), (3, 0), (4, 4), (5, 0), (5, 4), (6, 0))
PLAN = tuple((slot, code, bank, k, offset)
             for slot, codes, banks, ops in ((2, (8, 9, 10, 11, 64), range(2), FULL),
                                             (1, (8, 10, 11, 64), (0,), PEER))
             for bank in banks for code in codes for k, offset in ops)
HEADER = Struct(">51I")
ROWS = {1: Struct(">49I"), 2: Struct(">57I"), 3: Struct(">57I")}
HEAD = ("magic version ready failed count stride completed pc age settle recovery "
        "base2 base1 mode2 mode1 type2 type1 auto2 auto1").split()
ROW_HEAD = ("sequence visit slot code kind bank offset address instruction failed mi_before mi_after "
            "ri_before ri_after lane_hi lane_lo").split()
TRACE = ("command restore seed_hi seed_lo mode_lo mode_hi write_lo write_hi tap_lo tap_hi raw_hi raw_lo "
         "weak_lo weak_hi weak restore_lo restore_hi preseed_lo preseed_hi preseed_hi_data preseed_lo_data "
         "written_lo written_hi written_hi_data written_lo_data auto_lo auto_hi auto").split()


def delta(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def decode(raw):
    header = HEADER.unpack_from(raw)
    r = dict(zip(HEAD, header[:19], strict=True))
    row_format = ROWS.get(r["version"])
    if (r["magic"] != 0x524D5731 or row_format is None or r["count"] != 2 * len(PLAN) or
            r["stride"] != row_format.size):
        raise ValueError("Unknown manual width packet")
    if len(raw) != HEADER.size + r["count"] * row_format.size:
        raise ValueError("Wrong manual width packet size")
    if r["version"] == 3:
        r["delay_slots"] = r.pop("age")
    r["before"] = dict(zip(FIELDS, header[19:35], strict=True))
    r["after"] = dict(zip(FIELDS, header[35:], strict=True))
    r["sha256"] = sha256(raw).hexdigest()
    r["rows"] = []
    for i, w in enumerate(row_format.iter_unpack(raw[HEADER.size:])):
        if not w[0]:
            continue
        row = dict(zip(ROW_HEAD, w[:16], strict=True))
        t = dict(zip(TRACE, w[16:44], strict=True))
        end = 44
        if r["version"] >= 2:
            repeat = ("preseed_repeat_lo preseed_repeat_hi preseed_repeat_hi_data preseed_repeat_lo_data "
                      "written_repeat_lo written_repeat_hi written_repeat_hi_data written_repeat_lo_data").split()
            end += len(repeat)
            t.update(zip(repeat, w[44:end], strict=True))
        row.update(index=i, name=NAMES[row["kind"]], trace=t, guards=w[end:end + 4], peer_changed=w[end + 4])
        row["raw"] = t["raw_hi"] << 32 | t["raw_lo"]
        row["lane"] = row["lane_hi"] << 32 | row["lane_lo"]
        row["opening"] = [delta(t["tap_lo"], t["write_hi"]), delta(t["tap_lo"], t["write_lo"])]
        row["age"] = [delta(t["tap_lo"], t["write_hi"]), delta(t["tap_hi"], t["write_lo"])]
        row["mode_age"] = [delta(t["tap_lo"], t["mode_hi"]), delta(t["tap_hi"], t["mode_lo"])]
        row["elapsed"] = delta(t["tap_hi"], t["tap_lo"])
        r["rows"].append(row)
    return r


def width_mask(row):
    kind, offset = row["kind"], row["offset"]
    if not kind:
        return 0
    sizes = SIZES[kind]
    return ((1 << (8 * sizes)) - 1) << ((8 - sizes - offset) * 8)


def response_bits(row):
    return row["lane"] << ((8 - SIZES[row["kind"]] - row["offset"]) * 8)


def functional(r):
    issues = []
    if not r["ready"] or len(r["rows"]) != r["completed"] or r["completed"] != r["count"] or r["failed"]:
        issues.append(("guest result", r["completed"], r["failed"]))
    if not quiet(r["before"]) or not quiet(r["after"]):
        issues.append(("quiet device envelope",))
    age_limits = (175, 192) if r["version"] == 3 else (96, 287)
    delay = r.get("delay_slots") if r["version"] == 3 else r.get("age")
    if (delay, r["settle"], r["recovery"], r["base2"], r["base1"], r["mode2"], r["mode1"]) != (
            12 if r["version"] == 3 else 96, 512, 4096, 0x501080, 0x335080, 0xA3F0100C, 0xA3F0080C):
        issues.append(("fixed launch or physical geometry",))
    for x in r["rows"]:
        t = x["trace"]
        v, i = divmod(x["index"], len(PLAN))
        slot, code, bank, kind, off = PLAN[i]
        offset = 8 + 8 * bank + off
        instr = (REGISTER[kind] << 26 | 6 << 21 | 11 << 16 | offset) if kind else 0x5825
        sequence = v * len(PLAN) + (len(PLAN) - i if v else i + 1)
        if (x["sequence"], x["visit"], x["slot"], x["code"], x["bank"], x["kind"], x["offset"],
            x["instruction"], x["address"]) != (sequence, v, slot, code, bank, kind, off,
                                               instr, r[f"base{slot}"] + offset):
            issues.append(("reciprocal order or load", x["index"]))
        exp = (PATTERN[0] << 32) | PATTERN[1]
        unsigned = x["raw"] & ((1 << (SIZES[kind] * 8)) - 1) if kind else 0
        negative = kind in SIGNED and unsigned >> (SIZES[kind] * 8 - 1)
        ext = unsigned | (((1 << 64) - 1) ^ ((1 << (SIZES[kind] * 8)) - 1)) if negative else unsigned
        if (x["raw"], x["lane"]) != (ext, unsigned) or (code == 64 and response_bits(x) != exp & width_mask(x)):
            issues.append(("extension or automatic value", sequence))
        def pairs(suffix):
            return tuple(t[f"{pair}{suffix}_{word}_data"] for pair in ("preseed", "written")
                         for word in ("hi", "lo"))

        if ((r["version"] == 1 or code == 64) and pairs("") != (*PATTERN, *PATTERN) or
                r["version"] >= 2 and pairs("_repeat") != (*PATTERN, *PATTERN) or
                x["peer_changed"] or not t["auto"] & 0x02000000):
            issues.append(("data or MODE restore", sequence))
        if not (age_limits[0] <= x["age"][0] <= age_limits[1] and x["elapsed"] >= 0
                and x["mi_before"] == x["mi_after"] and not (x["ri_before"] ^ x["ri_after"]) & ~0x10000):
            issues.append(("opening or MI/RI state", sequence))
    return issues


def compare_widths(report):
    """Compare overlapping bits in separate visits at the same nominal setup."""
    def key(row):
        return tuple(row[k] for k in ("visit", "slot", "code", "bank"))
    by_word = {(*key(x), x["offset"]): x for x in report["rows"] if x["kind"] == 5}
    pads = {key(x): x for x in report["rows"] if not x["kind"]}
    for row in report["rows"]:
        if not row["kind"]:
            continue
        word_offsets = (0, 4) if row["kind"] == 6 else (row["offset"] & ~3,)
        words = [by_word.get((*key(row), o)) for o in word_offsets]
        if any(x is None for x in words):
            continue
        mask = width_mask(row)
        ref = sum(response_bits(x) for x in words) & mask
        pad = pads.get(key(row))
        yield dict(sequence=row["sequence"], slot=row["slot"], code=row["code"], bank=row["bank"],
                   name=row["name"], offset=row["offset"], relevant=mask, cpu_response=response_bits(row),
                   word_reference=ref, xor=response_bits(row) ^ ref,
                   issue_brackets=[row["opening"], *(x["opening"] for x in words)],
                   read_minus_sham=None if not pad else row["elapsed"] - pad["elapsed"])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    r = decode(args.packet.read_bytes())
    r["issues"] = functional(r)
    r["lane_pairs"] = list(compare_widths(r))
    print(json.dumps(r, indent=2))
    return bool(args.check and r["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
