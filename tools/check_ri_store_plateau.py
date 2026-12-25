"""Compare DSR1 late terminal store tails with same-polarity quiet controls."""

import argparse
from collections import Counter
import json
from pathlib import Path

from check_ri_dirty_restart import EARLY, LATE_BANK_PLANS, LATE_PROFILES, decode, half, relative
from check_ri_store_admission import BANK, GEOMETRIES, projected_edge
from check_ri_store_pairs import cut_phase


def samples(packet):
    rows = [r for r in packet["rows"] if r["done"] and not r["flags"]]

    def control_key(row):
        return row["visit"], row["plan"] // LATE_BANK_PLANS, row["phase"], row["geometry"]

    quiet = {control_key(row): row for row in rows if row["lead"] == EARLY}
    for row in rows:
        metrics = row["metrics"]
        prefix = metrics["prefix"]
        phase = cut_phase(row, packet["origin"])
        reference = quiet.get(control_key(row))
        prefix_delta = tail_delta = None
        if reference:
            prefix_delta = prefix - reference["metrics"]["prefix"]
            if phase % 3 == cut_phase(reference, packet["origin"]) % 3:
                tail_delta = metrics["tail"] - reference["metrics"]["tail"]
        crossed = bool((row["pre"][2] ^ row["post"][2]) & BANK)
        edge = projected_edge(row) if metrics["next_index"] == 1 + crossed else None
        # For the before arm this is where the store would issue.
        issue = prefix + 18
        after_poll = 2 * relative(row["opening"][2], row["pre"][1]) + half(row["opening"]) + issue
        yield dict(
            visit=row["visit"], geometry=GEOMETRIES[row["geometry"]], lead=row["lead"],
            bank="rising" if row["plan"] < LATE_BANK_PLANS else "falling",
            launch_phase=row["phase"], cut_phase=phase, crossed=crossed,
            prefix=prefix, prefix_delta=prefix_delta, tail=metrics["tail"], tail_delta=tail_delta,
            age=[issue - endpoint for endpoint in reversed(edge)] if edge else None,
            issue_after_poll=after_poll,
        )


def graded(sample):
    """Identify the ROM's plateau and lower-bound witnesses."""
    age = sample["age"]
    lead = sample["lead"]
    if (sample["geometry"] == "before" or not 1560 <= lead <= 1580 or
            sample["prefix_delta"] != 0 or sample["cut_phase"] % 3 != 2 or
            not age or age[0] < 0 or age[1] > 90):
        return None
    return "plateau" if lead >= 1576 and age[0] >= 20 else "floor"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if packet["profile"] not in LATE_PROFILES:
            raise ValueError("Expected #2467/13 or /14")
        observed = list(samples(packet))
        mailbox = packet["mailbox"]
        result = mailbox and mailbox["result"]
        print(f"DSR1 /{packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, guest {result}")
        for bank in ("rising", "falling"):
            for geometry in ("allocate", "allocate-dwell"):
                subset = [s for s in observed if s["bank"] == bank and s["geometry"] == geometry
                          and s["lead"] != EARLY and s["prefix_delta"] == 0]
                counts = Counter(s["tail_delta"] for s in subset if s["tail_delta"] is not None)
                print(bank, geometry, "unchanged-prefix tail excess counts", dict(sorted(counts.items())))
                for kind in ("floor", "plateau"):
                    scored = [s["tail_delta"] for s in subset if graded(s) == kind]
                    if scored:
                        print(" ", kind, len(scored), "range", min(scored), max(scored))
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, samples=observed), indent=2) + "\n")
        if args.check and (packet["flags"] or len(observed) != packet["expected"] or
                           not result or result[0] not in (1, 3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("DSR1 late plateau qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
