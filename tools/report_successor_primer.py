#!/usr/bin/env python3
"""Decode the #1163 tapered-draw successor primer and signed Count intervals."""
import argparse
import json
from pathlib import Path
import struct


MAGIC = 0x54505231
ARMS = ("parked", "partial CURRENT", "terminal CURRENT with pipe busy")
FLAGS = ("setup", "schedule", "register state", "predecessor aperture",
         "completion", "draw", "guards")


def fields(keys, values):
    return dict(zip(keys.split(), values, strict=True))


def state(w):
    return fields("lo hi start end current status mi", w)


def from_offer(edge, offer):
    if not edge[1]:
        return None
    return [max(edge[0], offer[0]) - offer[1], edge[1] - offer[0]]


def clock(w, deadline):
    c = fields("arm old_start old_end old_gate next_start next_end marker epoch", w[:8])
    c.update(old_write=w[8:10], predecessor=state(w[10:17]),
             prepare=w[17:19], prepared_mi=w[19], offer=w[20:22],
             opening=state(w[22:29]), admission=w[29:31], advance=w[31:33],
             terminal=w[33:35], data=w[35:37], irq=w[37:39],
             marker_value=w[39], settled=state(w[40:47]))
    c["from_offer_count"] = {k: from_offer(c[k], c["offer"])
                             for k in ("admission", "advance", "terminal", "data", "irq")}
    edge = c["from_offer_count"]
    if c["offer"][1] and c["marker"]:
        if edge["data"] is None or edge["irq"] is None:
            c["legacy_400000"] = "unobserved"
        elif max(edge["data"][1], edge["irq"][1]) <= deadline:
            c["legacy_400000"] = "within"
        elif max(edge["data"][0], edge["irq"][0]) > deadline:
            c["legacy_400000"] = "after"
        else:
            c["legacy_400000"] = "straddles"
    return c


def decode(path):
    raw = path.read_bytes()
    if len(raw) < 116:
        raise ValueError("truncated TPR1 header")
    w = struct.unpack_from(">29I", raw)
    header = fields("magic version rows complete failed stride clock marker legacy_deadline "
                    "predecessor_start predecessor_bytes predecessor_hash target_start target_end target_hash",
                    w[:15])
    header["primer"] = w[15:]
    count, stride = header["complete"], header["stride"]
    if ((header["magic"], header["version"], header["rows"]) != (MAGIC, 1, 6)
            or stride != 688 or count > 6 or len(raw) != 116 + count * stride):
        raise ValueError("unexpected TPR1 packet length or header")
    rows = []
    for i in range(count):
        w = struct.unpack_from(f">{stride // 4}I", raw, 116 + i * stride)
        row = fields("arm failed vi_control h_start v_start sp ai_len ai_status ri_before ri_after "
                     "old_color old_depth target_color target_depth target_changed target_guards", w[:16])
        row.update(arm_name=ARMS[row["arm"]], ack=w[16:19], marker=w[19:21],
                   failures=[name for bit, name in enumerate(FLAGS) if row["failed"] & (1 << bit)])
        start = stride // 4 - 3 * 47
        row.update(marker_guard=[w[21:23], w[23:25]], marker_untouched=[w[25:28], w[28:31]])
        for j, stage in enumerate(("first", "repeat", "target")):
            pos = start + j * 47
            row[stage] = clock(w[pos:pos + 47], header["legacy_deadline"])
        rows.append(row)
    contrasts = []
    for cohort in (rows[:3], rows[3:][::-1]):
        if len(cohort) != 3:
            continue
        parked = cohort[0]["first"]["from_offer_count"]
        for visit in cohort[1:]:
            active = visit["first"]["from_offer_count"]
            contrasts.append({"arm": visit["arm_name"], "valid": not (cohort[0]["failed"] or visit["failed"]),
                              "active_minus_parked": {key: [a[0] - parked[key][1], a[1] - parked[key][0]]
                                                      for key, a in active.items() if a and parked[key]}})
    return {"header": header, "rows": rows, "contrasts": contrasts}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    report = decode(args.packet)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    for row in report["rows"]:
        c = row["first"]
        s = c["predecessor"]
        print(f'{row["arm_name"]}: CURRENT {s["current"]:06x}/{s["end"]:06x}, STATUS {s["status"]:03x}, '
              f'{c["from_offer_count"]}, errors {row["failures"]}')
    if args.check and (len(report["rows"]) != 6 or report["header"]["failed"]
                       or any(r["failed"] for r in report["rows"])):
        cli.error("TPR1 guest reported absent or failed visits")


if __name__ == "__main__":
    main()
