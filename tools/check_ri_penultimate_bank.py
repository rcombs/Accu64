"""Compare fixed-terminal DSR1 visits with three preceding-store treatments."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, PEN_PROFILES, decode
from check_ri_store_spacing import samples


def observations(packet):
    result = defaultdict(list)
    for row in samples(packet):
        result[row["falling"], row["placement"], row["gap"]].append(row)
    return result


def near(row):
    return (row["lead"] != EARLY and row["prefix_excess"] == 0 and row["matched_phase"] and
            row["age"] is not None and row["age"][0] >= 0 and row["age"][1] <= 106)


def contrasts(groups):
    """Pair identical prefix opening phases and intersecting realized BANK ages."""
    for falling in (False, True):
        for gap in (0, 24):
            local = groups[falling, "local refill", gap]
            for placement in ("other refill", "resident store"):
                other = groups[falling, placement, gap]
                for a in local:
                    if not near(a):
                        continue
                    matches = []
                    for b in other:
                        if (a["visit"], a["phase"]) != (b["visit"], b["phase"]) or not near(b):
                            continue
                        lo, hi = max(a["age"][0], b["age"][0]), min(a["age"][1], b["age"][1])
                        if lo <= hi:
                            distance = abs(sum(a["age"]) - sum(b["age"]))
                            matches.append((-distance, hi - lo, lo, hi, b))
                    if matches:
                        _, _, lo, hi, b = max(matches, key=lambda match: match[:2])
                        yield (falling, placement, gap), dict(
                            visit=a["visit"], phase=a["phase"], age=(lo, hi),
                            sw_phase=(a["sw_phase"] % 3, b["sw_phase"] % 3),
                            local_lead=a["lead"], other_lead=b["lead"],
                            local_age=a["age"], other_age=b["age"],
                            local_excess=a["tail_excess"], other_excess=b["tail_excess"],
                            signed=b["tail_excess"] - a["tail_excess"])


def limits(values):
    values = list(values)
    return (min(values), max(values)) if values else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in PEN_PROFILES:
            raise ValueError("Expected #2467/17 or /18")
        result = packet["mailbox"] and packet["mailbox"]["result"]
        print(f'DSR1 /{packet["profile"]} {packet["complete"]}/{packet["expected"]} visits, '
              f'flags {packet["flags"]:#x}, guest {result}')
        groups = observations(packet)
        paired = defaultdict(list)
        for key, row in contrasts(groups):
            paired[key].append(row)
        for key, rows in sorted(groups.items()):
            quiet = [row for row in rows if row["lead"] == EARLY]
            edge = [row for row in rows if near(row)]
            falling, placement, gap = key
            print("falling" if falling else "rising", placement, gap,
                  "quiet prefix by phase", [sorted({r["prefix"] for r in quiet if r["phase"] == ph})
                                            for ph in range(6)],
                  "quiet terminal", sorted({r["tail"] for r in quiet}),
                  "near prefix excess", limits(r["prefix_excess"] for r in rows if r["lead"] != EARLY),
                  "unchanged-prefix near terminal excess", limits(r["tail_excess"] for r in edge),
                  f"({len(edge)} visits)")
            matches = paired[key]
            if matches:
                print("  opening-phase-paired signed terminal", limits(r["signed"] for r in matches),
                      "terminal residues", sorted({r["sw_phase"] for r in matches}),
                      "age", limits(n for r in matches for n in r["age"]), f"({len(matches)} pairs)")
        if args.json:
            args.json.write_text(json.dumps(dict(
                packet=packet, contrasts=[dict(falling=key[0], placement=key[1], gap=key[2], **row)
                                          for key, entries in paired.items() for row in entries],
            ), indent=2) + "\n")
        if args.check and (packet["flags"] or packet["complete"] != packet["expected"] or
                           sum(map(len, groups.values())) != packet["expected"] or not result or
                           result[0] != 8 or not result[2] <= result[1] <= result[3]):
            raise ValueError("DSR1 preceding-bank qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
