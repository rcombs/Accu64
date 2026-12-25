"""Compare paired DSR1 terminal stores at a shared cut phase and BANK age."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, PAIR_PROFILES, decode, half, relative
from check_ri_store_admission import BANK, GEOMETRIES, projected_edge


def cut_phase(row, origin):
    return (2 * relative(row["cut"][0], origin) + half(row["cut"])) % 6


def compare(packet):
    groups = defaultdict(dict)
    quiet = defaultdict(set)
    for row in packet["rows"]:
        if row["flags"] or not row["done"]:
            continue
        phase = cut_phase(row, packet["origin"])
        groups[row["visit"], row["plan"], row["geometry"]][row["dirty"]] = row
        if row["lead"] == EARLY:
            quiet[phase % 3, row["geometry"], row["dirty"]].add(row["metrics"]["tail"])

    for (visit, plan, geometry), group in sorted(groups.items()):
        if len(group) != 2:
            continue
        rows = [group[dirty] for dirty in range(2)]
        phases = [cut_phase(row, packet["origin"]) for row in rows]
        prefixes = [row["metrics"]["prefix"] for row in rows]
        tails = [row["metrics"]["tail"] for row in rows]
        ages, release, from_poll = [], [], []
        for row, phase, prefix, tail in zip(rows, phases, prefixes, tails):
            from_poll.append(2 * relative(row["opening"][2], row["pre"][1]) +
                             half(row["opening"]) + prefix + 18)
            crossed = bool((row["post"][2] ^ row["pre"][2]) & BANK)
            edge = projected_edge(row) if row["metrics"]["next_index"] == 1 + crossed else None
            age = [prefix + 18 - endpoint for endpoint in reversed(edge)] if edge else None
            ages.append(age)
            baseline = quiet[phase % 3, geometry, row["dirty"]]
            release.append([endpoint + tail - next(iter(baseline)) for endpoint in age]
                           if age and geometry and len(baseline) == 1 else None)

        overlap = None
        skew = None
        if all(ages):
            overlap = [max(age[0] for age in ages), min(age[1] for age in ages)]
            skew = [ages[1][0] - ages[0][1], ages[1][1] - ages[0][0]]
        interior = (geometry != 0 and phases[0] == phases[1] and prefixes[0] == prefixes[1] and
                    overlap is not None and overlap[0] <= overlap[1] and
                    all(0 <= age[0] <= age[1] <= 66 for age in ages))
        delta = [release[1][0] - release[0][1], release[1][1] - release[0][0]] if all(release) else None
        yield dict(visit=visit, plan=plan, geometry=geometry, lead=rows[0]["lead"],
                   launch_phase=rows[0]["phase"], cut_phases=phases, prefixes=prefixes,
                   tails=tails, tail_delta=tails[1] - tails[0], age=ages, age_overlap=overlap,
                   age_skew=skew, from_bank_poll=from_poll, bank_poll_skew=from_poll[1] - from_poll[0],
                   interior=interior, release=release, release_delta=delta)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in PAIR_PROFILES:
            raise ValueError("Expected #2467/11 or /12")
        pairs = list(compare(packet))
        mailbox = packet["mailbox"]
        result = mailbox and mailbox["result"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, guest {result}")
        counts = Counter(GEOMETRIES[pair["geometry"]] for pair in pairs if pair["interior"])
        separated = sum(pair["release_delta"] is not None and
                        not pair["release_delta"][0] <= 0 <= pair["release_delta"][1]
                        for pair in pairs if pair["interior"])
        print(f"Matched interior pairs by geometry: {dict(counts)}")
        print(f"Interior pairs with disjoint release brackets: {separated}")
        for pair in pairs:
            print("visit", pair["visit"], "phase", pair["launch_phase"], "lead", pair["lead"],
                  GEOMETRIES[pair["geometry"]], "cut phases", pair["cut_phases"], "prefix", pair["prefixes"],
                  "tail", pair["tails"], "dirty-clean", pair["tail_delta"], "ages", pair["age"],
                  "age skew", pair["age_skew"], "BANK poll skew", pair["bank_poll_skew"],
                  "interior", pair["interior"],
                  "release", pair["release"], "release delta", pair["release_delta"])
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, pairs=pairs), indent=2) + "\n")
        if args.check and (packet["flags"] or len(pairs) * 2 != packet["expected"] or
                           not result or result[0] not in (1, 3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("Paired store qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
