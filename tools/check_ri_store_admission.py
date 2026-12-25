"""Decode the DSR1 first-refresh admission sweep."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, PERIOD, decode, half, relative

BANK = 0x10000
GEOMETRIES = ("before", "allocate", "successor", "allocate-dwell", "successor-dwell")
QUIET_TAIL = (
    {2: (9, 57, 116, 81, 140)},
    {0: (9, 68, 142, 92, 162), 2: (9, 67, 142, 91, 161)},
)


def projected_edge(row):
    """First nominal edge bracket in CPU clocks from the timed opening."""
    pre, post, nxt = (row[key] for key in ("pre", "post", "next_edge"))
    opening, h = row["opening"][2], half(row["opening"])
    lo = relative(pre[0], opening) + PERIOD - 2
    hi = relative(pre[1], opening) + PERIOD + 2
    k = (relative(nxt[1], pre[1]) + PERIOD // 2) // PERIOD
    if k >= 1:
        margin = 2 * (k - 1)
        shift = (1 - k) * PERIOD
        lo = max(lo, relative(nxt[0], opening) + shift - margin)
        hi = min(hi, relative(nxt[1], opening) + shift + margin)
    if k == 1 and not (pre[2] ^ post[2]) & BANK:
        lo = max(lo, relative(post[0], opening))
    elif k == 2 and (pre[2] ^ post[2]) & BANK:
        hi = min(hi, relative(post[1], opening))
    if lo > hi:
        return None
    return [2 * lo - h, 2 * hi - h + 1]


def offer(row, origin, edge):
    """Describe the realized bin and report excess at the same cut phase."""
    cut_phase = (2 * (relative(row["cut"][0], origin) % 3) + half(row["cut"])) % 3
    quiet = QUIET_TAIL[row["dirty"]].get(cut_phase)
    geometry = row["geometry"]
    extra = row["metrics"]["tail"] - quiet[geometry] if quiet else None
    # No offer is executed in the before geometry. The offset is its
    # equivalent opening for comparisons with the independently run arms.
    issue = row["metrics"]["prefix"] + 18
    age = [issue - edge[1], issue - edge[0]] if edge else None
    crossed = bool((row["pre"][2] ^ row["post"][2]) & BANK)
    bin_name = "observed"
    if row["lead"] == EARLY:
        bin_name = "early"
    elif geometry == 0:
        bin_name = "before"
    elif quiet and age and row["metrics"]["next_index"] == (2 if crossed else 1):
        if 0 <= age[0] and age[1] <= 66:
            bin_name = "interior"
        elif age[1] <= -24 and not crossed:
            bin_name = "no-crossing"
    return dict(cut_phase=cut_phase, age=age, extra=extra, bin=bin_name)


def cohorts(packet):
    by_opening = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"] and r["metrics"]:
            by_opening[r["visit"], r["dirty"], r["phase"], r["lead"]][r["geometry"]] = r
    for (visit, dirty, phase, lead), group in sorted(by_opening.items()):
        early = by_opening.get((visit, dirty, phase, EARLY))
        if len(group) != 5 or not early or len(early) != 5:
            continue
        rows = [group[i] for i in range(5)]
        reference = [early[i] for i in range(5)]
        prefix = [r["metrics"]["prefix"] for r in rows]
        elapsed = [r["metrics"]["total"] for r in rows]
        baseline = [r["metrics"]["total"] for r in reference]
        added = [a - b for a, b in zip(elapsed, baseline)]
        ages = [r["metrics"]["age"] for r in rows]
        matched = max(a[0] for a in ages) <= min(a[1] for a in ages)
        edges = [projected_edge(row) for row in rows]
        yield dict(visit=visit, dirty=dirty, phase=phase, lead=lead, prefix=prefix,
                   elapsed=elapsed, added=added, matched=matched, edge=edges,
                   offer=[offer(row, packet["origin"], e) for row, e in zip(rows, edges)],
                   next_index=[row["metrics"]["next_index"] for row in rows])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in (9, 10):
            raise ValueError("Expected #2467/9 or /10")
        groups = list(cohorts(packet))
        result = packet["mailbox"] and packet["mailbox"]["result"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, guest {result}")
        counts = Counter((g["dirty"], GEOMETRIES[i], arm["bin"]) for g in groups
                         for i, arm in enumerate(g["offer"]))
        for (dirty, geometry, name), count in sorted(counts.items()):
            print("bin", name, "dirty", dirty, "geometry", geometry, "visits", count)
        for group in groups:
            print("visit", group["visit"], "dirty", group["dirty"], "lead", group["lead"],
                  "phase", group["phase"], "prefix", group["prefix"], "elapsed", group["elapsed"],
                  "added", group["added"], "edge", group["edge"], "matched", group["matched"],
                  "offer", group["offer"])
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, cohorts=groups), indent=2) + "\n")
        if args.check and (packet["flags"] or len(groups) * 5 != packet["expected"] or not result or
                           result[0] not in (3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("Store admission qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
