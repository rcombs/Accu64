#!/usr/bin/env python3
"""Read CPD1 brackets, source and destination data, and ROM verdicts."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">44I")
ROW = Struct(">H8BH25I")
FORWARD, REVERSE, VISITS = 0x150, 0x151, 1824
ARMS = ("register", "cart-nop", "store", "cart-independent", "cart-copy", "cart-alu")
CUTS = ("whole", "first-fetch", "before-lw", "after-lw")
LAYOUTS = ("loop", "straight")
CART_ARMS = frozenset(ARMS) - {"register", "store"}
CHECKS = {"absolute": ("timing_scored", 1548), "repeat": ("repeat_scored", 72), "slope": ("slope_scored", 72)}
VISIT_KEYS = ("requested_age", "layout", "gap", "arm", "words", "cut", "requested_phase",
              "repeated", "imem_caller", "cut_slot")
CONSOLE_BOOT = "SummerCart64 ROM-direct NTSC Expansion Pak"
DOM1 = [0x40, 0x12, 7, 3]
H_SYNC, BANK_PERIOD, BANK_MARGIN = 4095, 3944, 48
RI_BANK, RI_ENABLE = 0x10000, 0x20000


def delta(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def decode(data):
    mailbox = None
    if data[:4] != b"CPD1":
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated CPD1 header")
    magic, version, selector, flags, groups, elapsed, *state = HEADER.unpack_from(data)
    if (magic, version, groups) != (0x43504431, 1, 1) or selector not in (FORWARD, REVERSE):
        raise ValueError("Invalid CPD1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, selector):
        raise ValueError("Mailbox and CPD1 selector disagree")
    origin, count, expected, qualified_cart, stride, h_sync, leap = state[-7:]
    if (expected != VISITS or count > expected or stride != ROW.size or qualified_cart not in (0, 1) or
            len(data) != HEADER.size + count * stride):
        raise ValueError("Invalid CPD1 packet dimensions")
    rows = []
    for i in range(count):
        raw = ROW.unpack_from(data, HEADER.size + i * stride)
        age, layout, gap, arm, words, cut, phase, repeated, stub, cut_slot = raw[:10]
        if (layout >= len(LAYOUTS) or gap > 2 or arm >= len(ARMS) or cut >= len(CUTS) or phase >= 6 or
                repeated > 1 or stub > 1 or words not in (1, 2, 4, 8, 16, 64)):
            raise ValueError(f"Invalid CPD1 visit at row {i}")
        row_flags, actual_phase, coverage, sp, pi, first, last = raw[10:17]
        opening, closing, edge, ri = raw[17:20], raw[20:23], raw[23:25], raw[25:27]
        entry, terminal, pre_sync, post_sync, value, source, dest, done = raw[27:]
        open_half = delta(opening[1], opening[0]) - 1
        close_half = delta(closing[1], closing[0]) - 1
        rows.append(dict(index=i, requested_age=age, layout=LAYOUTS[layout], gap=gap,
                         arm=ARMS[arm], words=words, cut=CUTS[cut], requested_phase=phase,
                         phase=actual_phase, repeated=bool(repeated), imem_caller=bool(stub), cut_slot=cut_slot,
                         flags=row_flags, quiet=bool(coverage & 1), timing_scored=bool(coverage & 2),
                         repeat_scored=bool(coverage & 4), slope_scored=bool(coverage & 8),
                         sp=sp, pi=pi, output=[first, last],
                         opening=opening, closing=closing, edge=edge, ri=ri, entry=entry, terminal=terminal,
                         drain=[pre_sync, post_sync], value=value, source=source, dest=dest, done=bool(done),
                         bank_age=[delta(opening[2], edge[1]), delta(opening[2], edge[0])],
                         open_to_entry=delta(entry, opening[2]), open_to_exit=delta(terminal, opening[2]),
                         exit_to_return=delta(closing[0], terminal), exit_to_drain=delta(post_sync, terminal),
                         return_to_drain=delta(post_sync, closing[0]),
                         return_to_pre_sync=delta(pre_sync, closing[0]),
                         sync_count=delta(post_sync, pre_sync),
                         return_clocks=2 * delta(closing[0], opening[2]) + close_half - open_half))
    return dict(selector=selector, flags=flags, elapsed=elapsed, origin=origin, expected=expected,
                mailbox=mailbox, packet_sha256=sha256(data).hexdigest(),
                qualified_cart=bool(qualified_cart), horizontal=[h_sync, leap], restored=state[:10],
                cart=state[10:26], identity=state[26:31], rows=rows)


def qualified_identity(packet):
    signature, _, _, version, revision = packet["identity"]
    return (signature, version, revision) == (0x53437632, 0x00020014, 2)


def planned_absolute(row):
    return row["requested_age"] == 96 and row["words"] != 64


def guest_coverage(packet):
    rows = packet["rows"]
    totals = {name: {"scored": sum(r[flag] for r in rows), "expected": count}
              for name, (flag, count) in CHECKS.items()}
    return dict(checks=totals,
                complete=all(c["scored"] == c["expected"] for c in totals.values()),
                cart_omitted=sum(planned_absolute(r) and r["arm"] in CART_ARMS and not r["timing_scored"]
                                 for r in rows) if not packet["qualified_cart"] else 0,
                observational=sum(not planned_absolute(r) for r in rows))


def guest_verdict(packet, result=None):
    if isinstance(result, dict):
        result = result.get("mailbox", result)
        if "id" in result and (result.get("status"), result.get("id"), result.get("parameter")) != (
                0, 1457, packet["selector"]):
            raise ValueError("Guest result selector differs from the CPD1 packet")
        result = result.get("result")
    embedded = packet["mailbox"] and packet["mailbox"]["result"]
    if embedded and result is not None and embedded != result:
        raise ValueError("Guest result differs from the embedded mailbox verdict")
    result = embedded if result is None else result
    if not isinstance(result, list) or len(result) != 4 or not all(isinstance(x, int) for x in result):
        raise ValueError("A raw CPD1 payload needs a guest verdict in --result")
    if packet["qualified_cart"] != qualified_identity(packet):
        raise ValueError("CPD1 cartridge eligibility flag disagrees with its identity")
    rows = packet["rows"]
    return dict(passed=passing_result(result) and not packet["flags"] and len(rows) == packet["expected"] and
                all(r["done"] and not r["flags"] for r in rows), verdict=result, **guest_coverage(packet))


def require_profile(packet, reference, receipt):
    if (receipt.get("mode"), receipt.get("boot")) != ("cold", CONSOLE_BOOT):
        raise ValueError("Reference receipt must identify a cold direct SummerCart64 NTSC Expansion Pak capture")
    boot_flags = receipt.get("boot_flags", [])
    if (len(boot_flags) != 4 or int(boot_flags[0], 16) != 0x800000 or
            (int(boot_flags[2], 16) & 0xffff00) != 0x10000):
        raise ValueError("Reference receipt has incompatible NTSC Expansion Pak boot flags")
    rom = receipt.get("rom", "")
    if len(rom) != 64 or len(bytes.fromhex(rom)) != 32:
        raise ValueError("Reference receipt is missing the scoped ROM SHA-256")
    if (not reference["mailbox"] or receipt.get("mailbox") != reference["mailbox"] or
            receipt.get("packet_sha256") != reference["packet_sha256"]):
        raise ValueError("Reference receipt does not identify the supplied CPD1 mailbox and payload")
    if not reference["qualified_cart"] or not qualified_identity(reference) or not guest_verdict(reference)["passed"]:
        raise ValueError("Reference requires a passing CPD1 mailbox from the qualified cartridge")
    if packet["selector"] != reference["selector"]:
        raise ValueError("CPD1 selector differs from the reference profile")
    for label, capture in (("Candidate", packet), ("Reference", reference)):
        cart = capture["cart"]
        if cart[2:4] != [512, 1] or cart[8:12] != DOM1 or cart[4:8] != cart[12:16]:
            raise ValueError(f"{label} PI timing tuple or restoration is incompatible with CPD1")
        if capture["horizontal"] != [H_SYNC, H_SYNC << 16 | H_SYNC]:
            raise ValueError(f"{label} clock settings are incompatible with CPD1")
    if packet["cart"][:3] != reference["cart"][:3]:
        raise ValueError("CPD1 cartridge source address, pattern offset or page differs from the reference")
    if (packet["restored"][8] ^ reference["restored"][8]) & ~RI_BANK:
        raise ValueError("CPD1 RI clock settings differ from the reference")


def qualified_opening(packet, row, clocks, ri):
    """Apply the ROM's quiet eligibility test to the reference duration."""
    opening, closing, edge = row["opening"], row["closing"], row["edge"]
    half = delta(opening[1], opening[0]) - 1
    close_half = delta(closing[1], closing[0]) - 1
    expected_end = (clocks + half + 9) // 2
    return (row["done"] and half in (0, 1) and close_half in (0, 1) and
            delta(opening[2], opening[0]) == 4 and delta(closing[2], closing[0]) == 3 and
            row["phase"] == row["requested_phase"] == 2 * (delta(opening[2], packet["origin"]) % 3) + half and
            (row["ri"][0] & (RI_BANK | RI_ENABLE)) == (RI_BANK | RI_ENABLE) and
            all((value & ~RI_BANK) == ri for value in row["ri"]) and delta(edge[1], edge[0]) <= 128 and
            delta(opening[0], edge[1]) >= max(BANK_MARGIN, row["requested_age"]) and
            delta(opening[2], edge[0]) + expected_end < BANK_PERIOD - BANK_MARGIN)


def paired_checks(rows):
    """Find the same first/repeat and two/sixteen-word pairs used by the ROM."""
    repeats, slopes, lengths = [], [], {}
    for i, row in enumerate(rows):
        if not row["repeated"]:
            continue
        previous = rows[i - 1]
        if (not i or any(previous[key] != row[key] for key in VISIT_KEYS if key != "repeated") or
                previous["repeated"] or row["words"] not in (2, 16) or row["arm"] != "cart-copy"):
            raise ValueError(f"Invalid CPD1 repeat pair at row {i}")
        repeats.append((i - 1, i))
        pair = lengths.setdefault((row["layout"], row["gap"], row["requested_phase"]), {})
        if row["words"] in pair:
            raise ValueError(f"Duplicate CPD1 length pair at row {i}")
        pair[row["words"]] = i
        if 2 in pair and 16 in pair:
            slopes.extend(((pair[2] - 1, pair[16] - 1), (pair[2], pair[16])))
    return repeats, slopes


def compare_reference(packet, reference, receipt):
    require_profile(packet, reference, receipt)
    refs, rows = reference["rows"], packet["rows"]
    planned = {i for i, row in enumerate(refs) if planned_absolute(row)}
    repeats, slopes = paired_checks(refs)
    checks = {
        "absolute": planned,
        "repeat": {b for _, b in repeats},
        "slope": {b for _, b in slopes},
    }
    for name, indices in checks.items():
        flag, expected = CHECKS[name]
        if len(indices) != expected or indices != {i for i, row in enumerate(refs) if row[flag]}:
            raise ValueError(f"Reference profile has missing or incompatible {name} coverage")
    for i, row in enumerate(rows):
        if any(row[key] != refs[i][key] for key in VISIT_KEYS):
            raise ValueError(f"CPD1 visit schedule differs from the reference at row {i}")

    whole = {i for i in planned if refs[i]["cut"] == "whole"}
    stats = {name: {"expected": len(indices), "matched": 0, "mismatched": 0, "missing": 0}
             for name, indices in {**checks, "whole": whole, "prefix": planned - whole}.items()}
    details, eligible = [], set()

    for i in sorted(planned):
        ref = refs[i]
        category = "whole" if ref["cut"] == "whole" else "prefix"
        clocks = ref["return_clocks"]
        ri = ref["ri"][0] & ~RI_BANK
        if not qualified_opening(reference, ref, clocks, ri):
            raise ValueError(f"Reference row {i} lacks a qualified opening")
        if i >= len(rows) or not qualified_opening(packet, rows[i], clocks, ri):
            status = "missing"
            details.append(dict(check="absolute", row=i, reason="Missing or incompatible quiet opening"))
        else:
            eligible.add(i)
            row = rows[i]
            keys = ("open_to_entry", "open_to_exit", "return_clocks", "return_to_pre_sync",
                    "return_to_drain", "value", "source", "dest", "output")
            changes = {key: [ref[key], row[key]] for key in keys if ref[key] != row[key]}
            status = "mismatched" if changes else "matched"
            if changes:
                details.append(dict(check="absolute", row=i, changes=changes))
        stats["absolute"][status] += 1
        stats[category][status] += 1

    for kind, pairs in (("repeat", repeats), ("slope", slopes)):
        for a, b in pairs:
            if a not in eligible or b not in eligible:
                status = "missing"
                details.append(dict(check=kind, rows=[a, b], reason="Missing or incompatible quiet opening"))
            else:
                expected = refs[b]["return_clocks"] - refs[a]["return_clocks"]
                observed = rows[b]["return_clocks"] - rows[a]["return_clocks"]
                status = "matched" if observed == expected else "mismatched"
                if status == "mismatched":
                    details.append(dict(check=kind, rows=[a, b], changes={"return_difference": [expected, observed]}))
            stats[kind][status] += 1
    return dict(passed=not details, checks=stats, details=details, selector=reference["selector"],
                reference_identity=reference["identity"], rom=receipt["rom"],
                packet_sha256=reference["packet_sha256"], horizontal=reference["horizontal"], pi=DOM1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--result", type=Path, help="Guest result JSON for a raw payload")
    parser.add_argument("--json", type=Path, help="Write decoded brackets, coverage and comparison")
    parser.add_argument("--require-complete-coverage", action="store_true", help="Require all guest timing checks")
    parser.add_argument("--reference", type=Path, help="Opt in to timing comparison with an original-console mailbox")
    parser.add_argument("--reference-receipt", type=Path, help="Cold capture receipt for --reference")
    args = parser.parse_args()
    if bool(args.reference) != bool(args.reference_receipt):
        parser.error("--reference and --reference-receipt are used together")

    try:
        packet = decode(args.capture.read_bytes())
        result = json.loads(args.result.read_text()) if args.result else None
        guest = guest_verdict(packet, result)
        packet["guest"] = guest
        print(f"CPD1 #1457/{packet['selector']:03x}, {len(packet['rows'])}/{packet['expected']} visits, "
              f"guest {'PASS' if guest['passed'] else 'FAIL'}")
        coverage = ", ".join(f"{c['scored']}/{c['expected']} {name}" for name, c in guest["checks"].items())
        print(f"Guest timing coverage {'complete' if guest['complete'] else 'INCOMPLETE'}: {coverage}")
        if guest["cart_omitted"]:
            print(f"Unrecognized cartridge: guest omitted {guest['cart_omitted']} cartridge-dependent absolute checks")
        print(f"Guest cartridge identity {' '.join(f'{value:08x}' for value in packet['identity'])}; "
              f"{guest['observational']} observational visits")
        if not guest["passed"]:
            flags = Counter(row["flags"] for row in packet["rows"] if row["flags"])
            print(f"Guest verdict {guest['verdict']}, header flags {packet['flags']:#x}, row flags {dict(flags)}")

        reference_ok = True
        if args.reference:
            reference = decode(args.reference.read_bytes())
            comparison = compare_reference(packet, reference, json.loads(args.reference_receipt.read_text()))
            packet["reference_comparison"] = comparison
            reference_ok = comparison["passed"]
            identity = " ".join(f"{value:08x}" for value in comparison["reference_identity"])
            print(f"Console profile #{1457}/{comparison['selector']:03x}, identity {identity}, ROM {comparison['rom']}")
            print(f"Host reference comparison {'MATCH' if reference_ok else 'DIFFERS'}")
            for name, c in comparison["checks"].items():
                print(f"  {name}: {c['matched']}/{c['expected']} matched, "
                      f"{c['mismatched']} mismatched, {c['missing']} missing")
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if not guest["passed"] or not reference_ok or (args.require_complete_coverage and not guest["complete"]):
            return 1
        return 0
    except (OSError, TypeError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
