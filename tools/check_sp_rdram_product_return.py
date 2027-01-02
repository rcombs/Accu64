#!/usr/bin/env python3
"""Decode RPT1 product-store and return captures."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s62I")
ROW = Struct(">32I")
MASK = 0xffffffff
FORMS = ("short", "reg-none", "reg-hi", "reg-lo", "reg-both",
         "mul-none", "mul-hi", "mul-lo", "mul-both")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    magic, version, test_id, profile, expected, count, stride, flags, origin, wrapper, target, output, restored, *state = (
        HEADER.unpack_from(raw))
    if ((magic, version, stride) != (b"RPT1", 1, ROW.size) or test_id not in (4172, 4173)
            or profile not in (0, 1, 2) or expected != (108 if profile else 54)
            or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid RPT1 header")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        form, phase, age, errors, clocks = w[:5]
        cell = expected - 1 - i if profile == 2 else i
        if (form, phase, age) != ((cell // 6) % 9, cell % 6, (320, 512)[cell // 54]):
            raise ValueError(f"Unexpected RPT1 coordinates at visit {i}")
        bank = w[5:7]
        stamp = w[7:13]
        outer_open, outer_close = stamp[2:4]
        call, returned_at, link, returned = w[13:17]
        rows.append(dict(form=FORMS[form], phase=phase, age=age, clocks=clocks, flags=errors,
                         bank=bank, stamp=stamp, call=call, returned_at=returned_at, link=link, returned=returned,
                         inner=(returned_at - call) & MASK, call_age=(call - outer_open) & MASK,
                         tail=(outer_close - returned_at) & MASK, call_count_residue=((call - origin) & MASK) % 3,
                         age_bracket=[(outer_open - t) & MASK for t in reversed(bank)],
                         product=w[17:19], hilo=w[19:21], ri=w[21:23], ri_end=w[23], done=w[24],
                         data=w[25:29], code_guard=w[29:31], sp_status=w[31]))
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (test_id, profile):
        raise ValueError("Mailbox selection disagrees with the RPT1 packet")
    return dict(id=test_id, profile=profile, expected=expected, count=count, flags=flags, origin=origin, mailbox=mailbox,
                wrapper=wrapper, target=target, output=output, restored=restored, before=state[:25],
                after=state[25:], rows=rows)


def contrasts(rows):
    matched = {(r["age"], r["phase"], r["form"]): r for r in rows}
    for age, phase in sorted({key[:2] for key in matched}):
        if any((age, phase, f) not in matched for f in FORMS):
            continue
        cohort = {f: matched[age, phase, f] for f in FORMS}
        common = [max(r["age_bracket"][0] for r in cohort.values()),
                  min(r["age_bracket"][1] for r in cohort.values())]
        for producer in ("reg", "mul"):
            for mask in ("hi", "lo", "both"):
                a = cohort[f"{producer}-none"]
                b = cohort[f"{producer}-{mask}"]
                reference = cohort["short"]
                yield dict(age=age, phase=phase, producer=producer, stores=mask, bank=common,
                           clocks=b["clocks"] - a["clocks"], ticks=b["inner"] - a["inner"],
                           over_short=b["clocks"] - reference["clocks"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Check packet flags and the ROM verdict when supplied")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    p["contrasts"] = list(contrasts(p["rows"]))
    print(f"RPT1 #{p['id']} /{p['profile']}: {p['count']}/{p['expected']} visits, flags {p['flags']:#x}")
    for r in p["contrasts"]:
        print(r)
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    verdict_failed = False
    if p["mailbox"]:
        kind, value, lower, upper = p["mailbox"]["result"]
        verdict_failed = kind != 8 or value != lower or value != upper
    return int(args.check and (verdict_failed or p["flags"] or not p["restored"]
                               or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
