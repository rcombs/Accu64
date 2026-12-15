#!/usr/bin/env python3
"""Decode SWZ1 paced SP writer, render checks and matched END comparisons."""
import argparse
import json
from pathlib import Path
import struct

from report_matched_placement import between, bounds, decode_clock, named, overlap, timing


MAGIC = 0x53575A31
MODES = ("parked", "176-byte fast", "176-byte slow", "mixed fast")
DEPTHS = ("all passing", "mixed Z", "NOP")
ROWS = 20
STRIDE = 1300
FLAGS = ("setup", "schedule", "DPC state", "backlog", "completion", "draw", "guards", "SP payload")


def sp_state(words):
    return named("lo hi completed status dram rd_len wr_len mi", words)


def committed(count, mixed):
    if not mixed:
        return {"long_writes": count, "short_writes": 0, "reads": 0}
    groups, tail = divmod(count, 9)
    return {"long_writes": groups * 6 + min(tail, 6),
            "short_writes": groups * 2 + max(0, tail - 6), "reads": groups}


def decode_row(words):
    row = named("mode far_device depth_kind failed requested longs shorts reads color depth source "
                "writer origin horizontal vertical control width x_scale y_scale ri_before ri_after "
                "ai_len ai_status command_hash seed_hash color_hash depth_hash color_changed depth_changed "
                "rejected bad_pixels bad_payload guard_before_color guard_after_color guard_before_depth "
                "guard_after_depth sp_ack sp_pc sp_irq_at_dp low_coverage", words[:40])
    row.update(at_dp=sp_state(words[40:48]), settled=sp_state(words[48:56]),
               sp_irq=words[56:58], clock=decode_clock(words[58:]),
               mode_name=MODES[row["mode"]], depth_name=DEPTHS[row["depth_kind"]],
               devices={name: row[name] // 0x200000 for name in ("color", "depth", "source", "writer", "origin")},
               failures=[name for i, name in enumerate(FLAGS) if row["failed"] & (1 << i)])
    for stage in ("at_dp", "settled"):
        row[stage]["transfers"] = committed(row[stage]["completed"], row["mode"] == 3)
    if row["requested"] and row["sp_irq"][1]:
        row["release_to_sp_irq"] = between(row["sp_irq"], row["clock"]["release"])
    return row


def compare(active, parked):
    a, b = active["clock"], parked["clock"]
    matches = [i for i, (x, y) in enumerate(zip(a["offers"], b["offers"], strict=True))
               if x["hi"] and y["hi"] and overlap(bounds(x), bounds(y))]
    gap = max(max(0, x["lo"] - y["hi"], y["lo"] - x["hi"])
              for x, y in zip(a["offers"], b["offers"], strict=True))
    first, second = timing(active), timing(parked)
    return {"depth": active["depth_name"], "split": bool(active["far_device"]), "mode": active["mode_name"],
            "matching_offer_slots": matches, "maximum_offer_gap": gap, "matching_release": overlap(a["release"], b["release"]),
            "matching_launch_line": a["beam_open"] == b["beam_open"],
            "valid": not (active["failed"] or parked["failed"]),
            "active_count": first, "parked_count": second,
            "active_minus_parked_count": {k: between(first[k], second[k]) for k in first.keys() & second.keys()},
            "cursor_deltas": [x[1]["current"] - y[1]["current"] for x, y in zip(a["dpc"], b["dpc"], strict=True)]}


def decode(path):
    data = path.read_bytes()
    if len(data) < 92:
        raise ValueError("truncated SWZ1 header")
    header = named("magic version rows complete failed stride mode color depth_near depth_far scan scan_hash "
                   "commands texture texture_hash writer source code long_bytes short_bytes read_bytes "
                   "fast_wait slow_wait", struct.unpack_from(">23I", data))
    count = header["complete"]
    if ((header["magic"], header["version"], header["rows"], header["stride"]) != (MAGIC, 1, ROWS, STRIDE)
            or count > ROWS or len(data) != 92 + count * STRIDE):
        raise ValueError("invalid SWZ1 record length or header")
    rows = [decode_row(struct.unpack_from(">325I", data, 92 + i * STRIDE)) for i in range(count)]
    pairs = []
    for i in range(0, count, 4):
        group = rows[i:i + 4]
        parked = next((r for r in group if not r["mode"]), None)
        if parked:
            pairs.extend(compare(r, parked) for r in group if r["mode"])
    return {"header": header, "rows": rows, "pairs": pairs}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    report = decode(args.packet)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    for r in report["rows"]:
        print(f'{r["depth_name"]}, split={r["far_device"]}, {r["mode_name"]}: '
              f'{r["at_dp"]["completed"]} at DP, {r["settled"]["completed"]}/{r["requested"]} '
              f'settled, color/Z {r["color_changed"]}/{r["depth_changed"]}, errors {r["failures"]}')
    for pair in report["pairs"]:
        count = pair["active_minus_parked_count"].get("final_end_to_raw_dp")
        print(f'{pair["depth"]}, split={pair["split"]}, {pair["mode"]}: '
              f'{len(pair["matching_offer_slots"])}/64 offers intersect, '
              f'maximum gap {pair["maximum_offer_gap"]}, {count} Count active minus parked')
    if args.check and (len(report["rows"]) != ROWS or report["header"]["failed"]
                       or any(r["failed"] for r in report["rows"])):
        cli.error("SWZ1 guest reported absent or failed visits")


if __name__ == "__main__":
    main()
