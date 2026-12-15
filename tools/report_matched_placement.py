#!/usr/bin/env python3
"""Decode #1156 MCP1 visits and compare phase-matched active/parked pairs."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct


MAGIC = 0x4D435031
ROWS = 128
OFFER_SLOTS = 64
OBSERVERS = ("transport", "color", "depth", "nop")
LAYOUTS = ("original", "color moved", "depth moved", "both moved")
PHASES = ("closed", "visible")
SOURCES = ("in-page", "seam")
FAILURES = ("setup", "end schedule", "register state", "backlog",
            "completion", "draw", "guards", "SP payload")


def named(keys, words):
    return dict(zip(keys.split(), words, strict=True))


def sample(words):
    return named("lo hi end current status mi", words)


def decode_clock(words):
    info = named("from end release_cmd marker_address marker_clear epoch beam_open", words[:7])
    info.update(start=words[7:9], release=words[9:11],
                early_sp=[named("lo hi status dram rd_len", words[i:i + 5]) for i in (11, 16)],
                offers=[named("target lo hi", words[i:i + 3]) for i in range(21, 213, 3)],
                dpc=[[sample(words[i:i + 6]), sample(words[i + 6:i + 12])]
                     for i in (213, 225, 237)],
                last_old=words[249:251], first_new=words[251:253],
                marker_value=words[253], marker_reads=words[254],
                terminal_current=words[255:257], raw_dp=words[257:259],
                terminal=sample(words[259:265]), ack=words[265], beam_close=words[266])
    return info


def decode_row(words):
    row = named("layout visible source_kind observer active failed color depth source "
                "origin horizontal vertical control x_scale y_scale ri_before ri_after ai_len "
                "ai_status command_hash color_hash depth_hash", words[:22])
    row.update(pixels=[words[22:24], words[24:26]], guards=[words[26:28], words[28:30]],
               settled_sp=named("lo hi remaining status mem dram dram_repeat", words[30:37]),
               **named("pc rd_len wr_len raw_sp ack_sp", words[37:42]),
               clock=decode_clock(words[42:309]),
               sp_after_dp=named("lo hi remaining status mem dram dram_repeat", words[309:]))
    return row


def between(a, b):
    """The signed interval for a minus b."""
    return [a[0] - b[1], a[1] - b[0]]


def bounds(sample):
    return [sample["lo"], sample["hi"]]


def overlap(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def timing(row):
    clock = row["clock"]
    first, final = (bounds(clock["offers"][i]) for i in (0, -1))
    result = {}
    for endpoint in ("terminal_current", "raw_dp"):
        if clock[endpoint][1]:
            result[f"first_end_to_{endpoint}"] = between(clock[endpoint], first)
            result[f"final_end_to_{endpoint}"] = between(clock[endpoint], final)
    if clock["first_new"][1]:
        # The negative read might have no lower bound. Keep that explicit.
        old = clock["last_old"]
        result["first_end_to_marker"] = [
            old[0] - first[1] if old[1] else None, clock["first_new"][1] - first[0]]
    return result


def compare(active, parked):
    live, idle = active["clock"], parked["clock"]
    shared = [i for i, (a, b) in enumerate(zip(live["offers"], idle["offers"], strict=True))
              if a["hi"] and b["hi"] and overlap(bounds(a), bounds(b))]
    phase = live["beam_open"] == idle["beam_open"]
    a, b = timing(active), timing(parked)
    delta = {key: between(a[key], b[key]) for key in a.keys() & b.keys()
             if None not in a[key] and None not in b[key]}
    return {
        "layout": LAYOUTS[active["layout"]],
        "beam": PHASES[active["visible"]],
        "source": SOURCES[active["source_kind"]],
        "observer": OBSERVERS[active["observer"]],
        "matching_offer_slots": shared,
        "matching_launch_line": phase,
        "all_offers_match": len(shared) == OFFER_SLOTS,
        "anchor_offers_match": all(slot in shared for slot in (0, 32, 63)),
        "matching_release": overlap(live["release"], idle["release"]),
        "matching_ri_snapshot": active["ri_before"] == parked["ri_before"],
        "valid": not (active["failed"] or parked["failed"]),
        "parked_count": b,
        "active_count": a,
        "active_minus_parked_count": delta,
        "cursor_delta_at_cuts_bytes": [l[1]["current"] - p[1]["current"]
                                      for l, p in zip(live["dpc"], idle["dpc"], strict=True)],
    }


def decode(path):
    data = path.read_bytes()
    if len(data) < 48:
        raise ValueError("truncated MCP1 header")
    header = named("magic version count complete failed stride plane_bytes device_bytes "
                   "texture texture_hash code live", struct.unpack_from(">12I", data))
    stride = (42 + 267 + 7) * 4
    count = header["complete"]
    if ((header["magic"], header["version"], header["count"], header["stride"]) != (MAGIC, 1, ROWS, stride)
            or count > ROWS or len(data) != 48 + count * stride):
        raise ValueError("invalid MCP1 header, stride, or record length")
    rows = [decode_row(struct.unpack_from(">316I", data, 48 + i * stride)) for i in range(count)]
    for row in rows:
        for plane in ("color", "depth"):
            base = row[plane]
            row[f"{plane}_range"] = [base, base + header["plane_bytes"]]
            row[f"{plane}_device"] = base // header["device_bytes"]
        row["failures"] = [name for bit, name in enumerate(FAILURES) if row["failed"] & (1 << bit)]
    pairs = [compare(a, b) for a, b in zip(rows[::2], rows[1::2])]
    return {"header": header, "rows": rows, "pairs": pairs}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true", help="require a complete, passing functional packet")
    args = cli.parse_args()
    report = decode(args.packet)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    rows, pairs = report["rows"], report["pairs"]
    failures = Counter(name for row in rows for name in row["failures"])
    print(f"{len(rows)}/{ROWS} MCP1 visits. Failures {dict(failures)}.")
    for pair in pairs:
        if pair["observer"] != "transport" or not pair["valid"]:
            continue
        key = "final_end_to_raw_dp"
        print(f'{pair["beam"]}, {pair["layout"]}, {pair["source"]}, '
              f'{len(pair["matching_offer_slots"])}/{OFFER_SLOTS} offers intersect, '
              f'parked {pair["parked_count"].get(key)}, '
              f'active minus parked {pair["active_minus_parked_count"].get(key)} Count')
    if args.check and (len(rows) != ROWS or report["header"]["failed"] or failures):
        cli.error("MCP1 guest reported absent or failed visits")


if __name__ == "__main__":
    main()
