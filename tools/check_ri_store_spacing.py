"""Decode DSR1 spacing before the terminal allocating store."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, SPACE_PROFILES, cycles, decode, half, relative
from check_ri_store_admission import BANK, projected_edge

SW_CLOCK = 2


def samples(packet):
    rows = [r for r in packet["rows"] if r["done"] and not r["flags"]]

    def key(row):
        return row["visit"], row["phase"], row["geometry"], row.get("falling")

    def sw_phase(row):
        return (2 * relative(row["offer"], packet["origin"]) + half(row["cut"]) + SW_CLOCK) % 6

    quiet = {key(row): row for row in rows if row["lead"] == EARLY}
    for r in rows:
        reference = quiet.get(key(r))
        prefix = r["metrics"]["prefix"]
        tail = r["metrics"]["tail"] - r["gap"]
        spacing = 2 * relative(r["offer"], r["cut"][0])
        prefix_excess = prefix - reference["metrics"]["prefix"] if reference else None
        tail_excess = r["metrics"]["tail"] - reference["metrics"]["tail"] if reference else None
        issue = (2 * relative(r["offer"], r["opening"][2]) +
                 half(r["cut"]) - half(r["opening"]) + SW_CLOCK)
        fired_after_poll = 2 * relative(r["opening"][2], r["pre"][1]) + half(r["opening"]) + issue
        crossed = bool((r["pre"][2] ^ r["post"][2]) & BANK)
        edge = projected_edge(r) if r["metrics"]["next_index"] == 1 + crossed else None
        age = [issue - bound for bound in reversed(edge)] if edge else None
        quiet_age = [v - prefix_excess for v in age] if age and prefix_excess is not None else None
        cut_age = [v - spacing - SW_CLOCK for v in quiet_age] if quiet_age is not None else None
        planned = fired_after_poll - prefix_excess if prefix_excess is not None else None
        planned_age = ([planned, planned + 2 * relative(r["pre"][1], r["pre"][0]) + 1]
                       if planned is not None else None)
        phase = sw_phase(r)
        placement = {k: r[k] for k in ("placement", "falling") if k in r}
        yield dict(visit=r["visit"], phase=r["phase"], sw_phase=phase, gap=r["gap"],
                   shift=r["shift"], lead=r["nominal_lead"], gate=r["lead"], terminal=r["terminal"],
                   prefix=prefix, spacing=spacing, tail=tail, prefix_excess=prefix_excess,
                   tail_excess=tail_excess, age=age, quiet_age=quiet_age, predicted_cut_age=cut_age,
                   planned_offer_from_pre=planned_age, issue_after_poll=fired_after_poll,
                   matched_phase=reference is not None and (phase - sw_phase(reference)) % 3 == 0,
                   **placement)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in SPACE_PROFILES:
            raise ValueError("Expected #2467/15 or /16")
        observed = list(samples(packet))
        result = packet["mailbox"] and packet["mailbox"]["result"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, guest {result}")
        groups = defaultdict(list)
        for row in observed:
            groups[row["shift"], row["gap"], row["lead"]].append(row)
        for (shift, gap, lead), rows in sorted(groups.items()):
            print("row", hex(shift), "gap", gap, "lead", lead,
                  "prefix", sorted({r["prefix_excess"] for r in rows if r["prefix_excess"] is not None}),
                  "tail", sorted({r["tail_excess"] for r in rows if r["tail_excess"] is not None}))
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, samples=observed), indent=2) + "\n")
        if args.check and (packet["flags"] or len(observed) != packet["expected"] or not result or
                           result[0] != 8 or not result[2] <= result[1] <= result[3]):
            raise ValueError("DSR1 pre-store spacing qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
