#!/usr/bin/env python3
"""Decode RPY1 raw captures and retain signed, matched page comparisons."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed

HEAD = """
magic version expected count flags profile stride code read_pc rsp_offer rsp_tap
beam_mode h v line origin begin elapsed
""".split()
FIELDS = """
owner cross request outgoing delay gate tap slots order swap probe flags owner_addr owner_bytes
source list target epoch release sp_done dp_offer dp_done current sp_polled dp_polled
demand_lo demand_hi result prime timeout owner_lo owner_hi marker_previous dp_offer_hi
dp_negative sp_negative marker_lo marker_hi beam_lo beam_hi fullsync_lo fullsync_hi irq_lo irq_hi
beam_before beam_at ri_before ri_after pre_end pre_status post_status offer_status tap_value
tap_status tap_end sp_addr sp_len sp_status dp_end dp_current dp_status raw_mi ack
sample_offset outgoing_word errors
""".split()
HEADER = Struct(f">{len(HEAD)}I")

OWNERS = ("empty", "sp-short", "sp-long", "mapped-dpc", "sp-out-long", "pi", "pi-sham")
TAPS = ("sham", "before-seam", "at-seam", "after-seam", "later", "tail",
        "sp-tag", "dpc-current", "sp-dram-addr", "pi-word")
OLD, NEW = 0x69784219, 0x573F1000
OLD_LIST, OLD_END = 0x1D1080, 0x1D1400


def relative(row, *fields, origin="epoch"):
    return [signed(row[f] - row[origin]) for f in fields]


def readiness(r):
    end = r["list"] + 8
    incumbent_end = OLD_END if r["owner"] == 3 else OLD_LIST
    if r["request"]:
        return "solo"
    if r["pre_end"] == end or r["pre_status"] & 0x600 == 0x600:
        return "dpc-ahead"
    if r["pre_end"] == incumbent_end and not (r["pre_status"] | r["post_status"]) & 0x200:
        if r.get("post_end") == incumbent_end:
            return "sp-ahead"
        if r["owner"] == 3 and r["tap_end"] == end:
            return "sp-ahead-latch-compatible"
    return "unresolved"


def decode(raw):
    header = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    version = header["version"]
    fields = FIELDS + (["sp_before", "post_end"] if version >= 2 else [])
    header_bytes = HEADER.size
    if version == 3:
        extra = Struct(">35I")
        (header["pi_owned"], header["pi_dram"], header["pi_cart"],
         *header["pi_expected"]) = extra.unpack_from(raw, header_bytes)
        header_bytes += extra.size
        fields += ["pi_irq_lo", "pi_irq_hi"]
    record = Struct(f">{len(fields)}I")
    if header["magic"] != 0x52505931 or version not in (1, 2, 3) or header["stride"] != record.size:
        raise ValueError("Invalid RPY1 header")
    if len(raw) != header_bytes + header["count"] * record.size:
        raise ValueError("Incomplete RPY1 rows")
    rows = []
    for words in record.iter_unpack(raw[header_bytes:]):
        r = dict(zip(fields, words, strict=True))
        r["owner_name"] = OWNERS[r["owner"]]
        r["tap_name"] = TAPS[r["tap"]]
        if r["timeout"] or not r["demand_hi"]:
            rows.append(r)
            continue
        r["demand_count"] = signed(r["demand_hi"] - r["demand_lo"])
        r["readiness"] = readiness(r)
        r["aperture"] = dict(
            owner_offer=relative(r, "owner_lo", "owner_hi"),
            release_lower=relative(r, "release")[0],
            end=relative(r, "dp_offer", "dp_offer_hi"),
            marker=relative(r, "marker_lo", "marker_hi"),
            demand=relative(r, "demand_lo", "demand_hi"),
            sp_done=relative(r, "sp_negative", "sp_done"),
            dpc_done=relative(r, "dp_negative", "dp_done"),
            fullsync=relative(r, "fullsync_lo", "fullsync_hi"),
            irq=relative(r, "irq_lo", "irq_hi"),
        )
        # The fast and normal runways take 22 and 106 issue slots before
        # the offer, excluding the delay loop's 3 slots per iteration.
        # The post-offer path adds
        # seven fixed slots plus the programmed landing delay. At most
        # one scalar slot issues per RSP clock (3/4 CPU Count on NTSC).
        runway = 22 if version >= 2 and r["delay"] == 4 else 106
        minimum_slots = runway + 3 * r["delay"] + 7 + r["slots"]
        r["rsp_observation_outer"] = [
            r["aperture"]["release_lower"] + (3 * minimum_slots // 4) - 1,
            r["aperture"]["marker"][1],
        ]
        if r["marker_lo"] == r["dp_offer_hi"]:
            r["marker_left_censored"] = True
            r["aperture"]["marker"][0] = r["rsp_observation_outer"][0]
        r["marker_from_owner_bracket"] = difference(r["aperture"]["marker"], r["aperture"]["owner_offer"])
        if 1 <= r["tap"] <= 6:
            r["observed"] = "old" if r["tap_value"] == OLD else "new"
        elif r["tap"] in (7, 8):
            r["observed"] = f"{r['tap_value']:08x}"
        elif r["tap"] == 9:
            r["observed"] = "old" if r["result"] ^ 0x5A5A == OLD else "new"
        if r.get("pi_irq_hi"):
            r["aperture"]["pi_irq"] = relative(r, "pi_irq_lo", "pi_irq_hi")
        rows.append(r)
    return header, rows


def group_key(row):
    return tuple(row[name] for name in (
        "owner", "cross", "request", "outgoing", "delay", "gate", "tap", "slots", "order", "swap"))


def compare(rows):
    groups = defaultdict(list)
    for r in rows:
        if not r["flags"] and "aperture" in r:
            groups[group_key(r)].append(r)
    results = []
    for key, cell in groups.items():
        if len(cell) != 2 or cell[0]["probe"] == cell[1]["probe"]:
            continue
        sp, dp = sorted(cell, key=lambda r: r["probe"] != r["swap"])
        a, b = sp["aperture"], dp["aperture"]
        matched = (sp["ri_before"] == dp["ri_before"] and
                   abs(a["release_lower"] - b["release_lower"]) <= 1 and
                   abs(a["demand"][0] - b["demand"][0]) <= 1 and
                   intersection(a["owner_offer"], b["owner_offer"]) and
                   intersection(a["end"], b["end"]) and
                   intersection(a["marker"], b["marker"]))
        results.append(dict(key=key, matched=bool(matched), sp_count=sp["demand_count"],
                            dpc_count=dp["demand_count"], delta=sp["demand_count"] - dp["demand_count"],
                            sp_readiness=sp["readiness"], dpc_readiness=dp["readiness"],
                            marker_delta=difference(a["marker"], b["marker"]),
                            sp_retirement_delta=difference(a["sp_done"], b["sp_done"]),
                            dpc_retirement_delta=difference(a["dpc_done"], b["dpc_done"])))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode as mailbox
        _, raw = mailbox(raw)
    header, rows = decode(raw)
    print(json.dumps(dict(header=header, rows=rows, comparisons=compare(rows)), indent=2))
    if args.check and (header["flags"] or header["count"] != header["expected"] or not rows or
                       any(r["flags"] or r["errors"] for r in rows)):
        parser.exit(1, "RPY1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
