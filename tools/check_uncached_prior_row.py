#!/usr/bin/env python3
"""Decode UPR1 and PIE1 primed instruction refill comparisons."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_instruction_miss import HEAD, HEADER, ROW, TRANSFERS, check as check_sim, elapsed, timing
from check_sp_instruction_parcel_edge import EXTRA
from scope_mailbox import decode as decode_mailbox

FIELDS = ROW + EXTRA + "prime_lo prime_hi prime_value prime_address sham".split()
ENTRY = Struct(f">{len(FIELDS)}I")
PRIMES = (0x440180, 0x440980)
PRIOR = 0xa0440100
SLOTS = (16, 17, 44, 45)
PLANS = [(slot, transfer, sham, prime) for slot in SLOTS for transfer in range(2)
         for sham in range(2) for prime in PRIMES]
PIE_DRY_SLOTS = (16, 17, 21, 24, 40, 44, 45, 48, 52)
PIE_PLANS = (
    [(slot, 1, sham, PRIMES[0]) for slot in range(16, 65) for sham in range(2)]
    + [(slot, 1, sham, PRIMES[1]) for slot in (*range(16, 29), *range(36, 55)) for sham in range(2)]
    + [(slot, 0, sham, prime) for slot in PIE_DRY_SLOTS for sham in range(2) for prime in PRIMES]
)
FORMATS = {0x55505231: (65, "UPR1", PLANS), 0x50494531: (70, "PIE1", PIE_PLANS)}


def compare(rows):
    by_key = {(r["visit"], r["slots"], r["transfer"], r["sham"], r["prime_address"]): r
              for r in rows if not r["flags"] and "irq" in r}
    for (visit, slot, transfer, sham, prime), row in by_key.items():
        references = []
        if prime == PRIMES[1]:
            for reference_visit in (visit, 1 - visit):
                references.append(("other_page_minus_same_page", (reference_visit, slot, transfer, sham, PRIMES[0])))
        if not sham:
            references.append(("lw_minus_ori", (visit, slot, transfer, 1, prime)))
        for kind, key in references:
            if key not in by_key:
                continue
            ref = by_key[key]
            yield dict(
                kind=kind, visit=visit, reference_visit=ref["visit"], slots=slot, transfer=TRANSFERS[transfer],
                arms=[row["arm"], ref["arm"]], prime_addresses=[prime, ref["prime_address"]],
                shams=[sham, ref["sham"]],
                prime_count=row["prime_count"] - ref["prime_count"],
                prior_count=row["prior_count"] - ref["prior_count"],
                entry_count=row["entry_count"] - ref["entry_count"],
                entry_clocks=(row["entry_clocks"] - ref["entry_clocks"]
                              if None not in (row["entry_clocks"], ref["entry_clocks"]) else None),
                prime_return_age=delta(row["prime_return"], ref["prime_return"]),
                prior_opening=delta(row["prior_opening"], ref["prior_opening"]),
                opening=delta(row["opening"], ref["opening"]), irq=delta(row["irq"], ref["irq"]),
                beam_release_overlap=shared(row["release_window"], ref["release_window"]),
                prime_opening_overlap=shared(row["prime_opening"], ref["prime_opening"]),
                prior_opening_overlap=shared(row["prior_opening"], ref["prior_opening"]),
                conflict_opening_overlap=shared(row["opening"], ref["opening"]),
                halves=[row["open_half"], ref["open_half"]],
                equal_ri_before=row["ri_before"] == ref["ri_before"],
                equal_ri_after=row["ri_after"] == ref["ri_after"],
            )


def edge_controls(rows):
    """Compare same-page live visits at realized openings shared by a control."""
    references = [r for r in rows if not r["flags"] and "irq" in r and
                  (not r["transfer"] or r["prime_address"] == PRIMES[1] or r["sham"])]
    for row in rows:
        if row["flags"] or "irq" not in row or not row["transfer"] or row["prime_address"] != PRIMES[0]:
            continue
        for ref in references:
            if ref["transfer"] and ref["prime_address"] == PRIMES[0]:
                if row["sham"]:
                    continue
                kind = "lw_minus_ori"
            else:
                if ref["sham"] != row["sham"] or (not ref["transfer"] and ref["prime_address"] != PRIMES[0]):
                    continue
                kind = "same_minus_adjacent_prime" if ref["transfer"] else "live_minus_dry"
            release = shared(row["release_window"], ref["release_window"])
            opening = shared(row["opening"], ref["opening"])
            if release is None or opening is None:
                continue
            yield dict(
                kind=kind, visits=[row["visit"], ref["visit"]], arms=[row["arm"], ref["arm"]],
                slots=[row["slots"], ref["slots"]], operation=row["operation"],
                release=release, opening=opening, halves=[row["open_half"], ref["open_half"]],
                equal_ri_before=row["ri_before"] == ref["ri_before"],
                equal_ri_after=row["ri_after"] == ref["ri_after"],
                prior_count=row["prior_count"] - ref["prior_count"],
                entry_count=row["entry_count"] - ref["entry_count"],
                entry_clocks=(row["entry_clocks"] - ref["entry_clocks"]
                              if None not in (row["entry_clocks"], ref["entry_clocks"]) else None),
                busy_polls=row["busy_polls"] - ref["busy_polls"], irq=delta(row["irq"], ref["irq"]),
            )


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    if len(raw) < HEAD.size:
        raise ValueError("short primed instruction refill header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    profile = FORMATS.get(h["magic"])
    if profile is None:
        raise ValueError("expected UPR1 or PIE1")
    parameter, name, plans = profile
    if info and (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, parameter, 0, name):
        raise ValueError(f"expected the #1510 {name} mailbox")
    if (h["version"], h["count"], h["stride"], h["per_visit"]) != (1, 2 * len(plans), ENTRY.size, len(plans)):
        raise ValueError(f"unexpected {name} format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError(f"invalid {name} packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        r = dict(zip(FIELDS, values, strict=True))
        visit, arm = divmod(i, len(plans))
        if visit:
            arm = len(plans) - 1 - arm
        if (r["visit"], r["arm"], r["mode"], (r["slots"], r["transfer"], r["sham"], r["prime_address"])) != (
            visit, arm, 1, plans[arm]
        ):
            raise ValueError(f"wrong {name} reciprocal order at row {i + 1}")
        r["prime_page"] = "same" if r["prime_address"] == PRIMES[0] else "other"
        r["operation"] = "ori" if r["sham"] else "lw"
        r["transfer_name"] = TRANSFERS[r["transfer"]]
        if r["release_hi"]:
            release = (r["release_lo"], r["release_hi"])
            r["release_window"] = interval(*release, r["edge_lo"], r["edge_hi"])
            for label, field in (("opening", "open"), ("arrival", "entered"), ("prime_opening", "prime_lo"),
                                 ("prime_return", "prime_hi"), ("prior_opening", "prior_lo"),
                                 ("prior_return", "prior_hi")):
                r[label] = interval(r[field], r[field], *release)
            r["prior_from_release"] = interval(r["prior_lo"], r["prior_hi"], *release)
            r["prime_from_release"] = interval(r["prime_lo"], r["prime_hi"], *release)
            r["prime_count"] = elapsed(r["prime_hi"], r["prime_lo"])
            r["prior_count"] = elapsed(r["prior_hi"], r["prior_lo"])
            r["prime_return_to_prior"] = elapsed(r["prior_lo"], r["prime_hi"])
            r["prior_return_to_open"] = elapsed(r["open"], r["prior_hi"])
            timing(r)
        if r["cause"] & 0x400:
            r["irq"] = interval(r["negative_lo"] or r["release_lo"], r["positive_hi"],
                                r["release_lo"], r["release_hi"])
            r["irq_has_negative"] = bool(r["negative_hi"])
        rows.append(r)
    result = dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=list(compare(rows)))
    if name == "PIE1":
        result["matched_openings"] = list(edge_controls(rows))
    return result


def check(data):
    check_sim(data)
    for r in data["rows"]:
        if (r["prior_address"] != PRIOR or r["prime_value"] != 0x3d82e614 or
                r["prior_value"] != (0x39a8 if r["sham"] else 0x5de239a8) or
                not 0 <= r["prime_count"] < 128 or not 0 <= r["prior_count"] < 128 or
                not 0 <= r["prime_return_to_prior"] < 32 or
                not 0 <= elapsed(r["open_before"], r["prior_hi"]) < 32):
            raise ValueError(f"Predecessor witness mismatch in visit {r['visit']} arm {r['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
