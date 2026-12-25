"""Decode DSR1 cut timings for a first dirty eviction in a mixed store train."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, MIX_MASKS, MIX_PROFILES, PERIOD, decode, half, relative
from check_ri_store_admission import BANK, projected_edge


def observations(packet):
    rows = [r for r in packet["rows"] if r["done"] and not r["flags"]]

    def key(row):
        return row["visit"], row["falling"], row["phase"], row["geometry"]

    quiet = {key(r): r["metrics"]["total"] for r in rows if r["lead"] == EARLY}
    for r in rows:
        metrics = r["metrics"]
        total = metrics["total"]
        baseline = quiet.get(key(r))
        crossed = bool((r["pre"][2] ^ r["post"][2]) & BANK)
        edge = projected_edge(r) if metrics["next_index"] == 1 + crossed else None
        record = dict(visit=r["visit"], plan=r["plan"], phase=r["phase"], falling=r["falling"],
                      lead=r["lead"], dirty=r["dirty"], endpoint=r["endpoint"], elapsed=total,
                      excess=total - baseline if baseline is not None else None,
                      pre_age=metrics["age"], closing_age=[total - v for v in reversed(edge)] if edge else None,
                      projected_quiet_age=[baseline - v for v in reversed(edge)]
                      if edge and baseline is not None else None)
        if "grid_bank" in r and baseline is not None:
            opening = r["opening"]
            record["grid_planned_age"] = (
                2 * (relative(opening[2], r["grid_bank"]) - PERIOD) + half(opening) + baseline)
        yield record


def before_cohorts(rows):
    groups = defaultdict(dict)
    for row in rows:
        if row["endpoint"] == "before" and row["excess"] is not None:
            groups[row["visit"], row["plan"]][row["dirty"]] = row
    for (visit, plan), cohort in sorted(groups.items()):
        if set(cohort) != set(MIX_MASKS):
            continue
        trio = [cohort[mask] for mask in MIX_MASKS]
        excess = [r["excess"] for r in trio]
        grid_ages = [r.get("grid_planned_age") for r in trio]
        yield dict(visit=visit, plan=plan, falling=trio[0]["falling"], lead=trio[0]["lead"],
                   phase=trio[0]["phase"], excess=excess, spread=max(excess) - min(excess),
                   grid_ages=grid_ages, projected=[r["projected_quiet_age"] for r in trio])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--phase-cohorts", action="store_true", help="show the three before cuts at each opening")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in MIX_PROFILES:
            raise ValueError("Expected #2467/19 through /22")
        rows = list(observations(packet))
        result = packet["mailbox"] and packet["mailbox"]["result"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, guest {result}, SW {packet['store']:#010x}")
        groups = defaultdict(list)
        for r in rows:
            groups[r["falling"], r["lead"], r["dirty"], r["endpoint"]].append(r)
        if args.phase_cohorts:
            for cohort in before_cohorts(rows):
                print(json.dumps(cohort))
        else:
            for key, group in sorted(groups.items()):
                falling, lead, dirty, endpoint = key
                values = [r["elapsed"] for r in group]
                excesses = [r["excess"] for r in group if r["excess"] is not None]
                print("falling" if falling else "rising", lead, f"dirty {dirty:#x}", endpoint,
                      "elapsed", [min(values), max(values)],
                      "excess", [min(excesses), max(excesses)] if excesses else None)
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, observations=rows), indent=2) + "\n")
        if args.check and (packet["flags"] or len(rows) != packet["expected"] or not result or
                           result[0] != 8 or not result[2] <= result[1] <= result[3]):
            raise ValueError("DSR1 mixed eviction qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
