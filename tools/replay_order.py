#!/usr/bin/env python3
"""Generate a batch replay from an Accu64 transcript or verify two replays."""

import argparse
from pathlib import Path
import re

from check_text import batches


ORDER_BEGIN = re.compile(r"ACCU64/1 ORDER BEGIN (\d+) (\d+)")
ORDER_ID = re.compile(r"ACCU64/1 ORDER ID (\d+)")
ORDER_END = re.compile(r"ACCU64/1 ORDER END (\d+)")
LIST_ID = re.compile(r"ACCU64/1 TEST (\d+) .+")


def saved_order(transcript, generation=None):
    active = None
    selected = None
    for line in transcript.splitlines():
        line = line.strip()
        if match := ORDER_BEGIN.fullmatch(line):
            active = int(match[1]), int(match[2]), []
        elif active is not None and (match := ORDER_ID.fullmatch(line)):
            active[2].append(int(match[1]))
        elif active is not None and (match := ORDER_END.fullmatch(line)):
            current, count, ids = active
            if int(match[1]) != current or not ids or len(ids) != count:
                raise ValueError("ORDER has a mismatched generation or row count")
            if len(set(ids)) != count or any(not 1 <= id <= 65535 for id in ids):
                raise ValueError("ORDER has invalid or duplicate IDs")
            if generation is None or current == generation:
                selected = current, ids
            active = None
    if selected is None:
        raise ValueError("No matching complete ORDER in the transcript")
    return selected


def legacy_order(transcript, generation, seed):
    rows = dict(batches(transcript)).get(generation)
    if rows is None:
        raise ValueError(f"No complete result batch for generation {generation}")
    ids = list(rows)
    # Match shuffle_order() in src/main.c for plain SHUFFLE.
    for remaining in range(len(ids), 1, -1):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        last, other = remaining - 1, (seed >> 8) % remaining
        ids[last], ids[other] = ids[other], ids[last]
    return ids


def replay_commands(ids):
    if not ids:
        raise ValueError("No test IDs to replay")
    yield "REPLAY BEGIN"
    command = "REPLAY"
    for id in ids:
        word = f" {id}"
        # Leave room for the newline in the ROM's 256-byte command buffer.
        if len(command) + len(word) > 254:
            yield command
            command = "REPLAY"
        command += word
    yield command
    yield f"REPLAY RUN {len(ids)}"


def replay_observation(transcript, generation):
    selected, ids = saved_order(transcript, generation)
    rows = dict(batches(transcript)).get(selected, {})
    if any(id not in rows or rows[id][0] == "PENDING" for id in ids):
        raise ValueError(f"Missing replay results for generation {selected}")
    skips = {id: rows[id][1] for id in ids if rows[id][0] == "SKIPPED"}
    return ids, skips


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="action", required=True)
    create = subs.add_parser("commands", help="Emit commands for a saved order")
    create.add_argument("transcript", type=Path)
    create.add_argument("--generation", type=int)
    create.add_argument("--legacy-seed", type=int, help="Reconstruct a plain SHUFFLE from an older ROM's result batch")
    create.add_argument("--common-with", type=Path, metavar="LIST", help="Keep only IDs in this other ROM's LIST capture")
    create.add_argument("--through", type=int, metavar="ID", help="Stop the replay after this test")
    compare = subs.add_parser("compare", help="Verify two captures have the same schedule and skipped rows")
    compare.add_argument("first", type=Path)
    compare.add_argument("second", type=Path)
    compare.add_argument("--first-generation", type=int)
    compare.add_argument("--second-generation", type=int)
    args = parser.parse_args()

    try:
        if args.action == "commands":
            transcript = args.transcript.read_text(errors="replace")
            if args.legacy_seed is None:
                _, ids = saved_order(transcript, args.generation)
            else:
                if args.generation is None or not 0 <= args.legacy_seed <= 0xFFFFFFFF:
                    raise ValueError("--legacy-seed needs a 32-bit seed and --generation")
                ids = legacy_order(transcript, args.generation, args.legacy_seed)
            if args.common_with:
                listed = {int(match[1]) for line in args.common_with.read_text(errors="replace").splitlines()
                          if (match := LIST_ID.fullmatch(line.strip()))}
                if not listed:
                    raise ValueError("No test IDs in the LIST capture")
                ids = [id for id in ids if id in listed]
            if args.through is not None:
                if args.through not in ids:
                    raise ValueError(f"Test {args.through} is missing from the replay order")
                ids = ids[:ids.index(args.through) + 1]
            for command in replay_commands(ids):
                print(command)
        else:
            first, first_skips = replay_observation(args.first.read_text(errors="replace"), args.first_generation)
            second, second_skips = replay_observation(args.second.read_text(errors="replace"), args.second_generation)
            if first != second:
                raise ValueError("Scheduled test ID order differs")
            if first_skips != second_skips:
                raise ValueError("Skipped test IDs or reasons differ")
            print(f"Matched order for {len(first)} scheduled IDs with {len(first_skips)} skipped")
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
