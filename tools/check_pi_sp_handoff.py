#!/usr/bin/env python3
"""Decode PSH1 SP payloads separately from PI cursor, status and IRQ."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEAD = Struct(">28I")
KEY = Struct(">HH8B")
ROW = Struct(">59I")
STRIDE = KEY.size + ROW.size
VISITS = {1: 486, 2: 518}
PI, SP, PAIR, DONOR = range(4)
CART, STATUS, IRQ_ONLY = 3, 5, 7
SP_GUARD = 0xf3248abc
PI_IRQ = 0x10


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def half(stamps):
    return (stamps[1] - stamps[0]) % 0x100000000 - 1


def decode_row(key, words, rsp_pc, rsp_entry, version):
    names = "bytes age buffer crossed layout role probe rsp_tap phase reserved".split()
    row = dict(zip(names, key, strict=True))
    t = words[35:]
    pi, release, tap, close = t[6:9], t[10:13], t[14:17], t[17:20]
    row.update(address=words[0], cart=words[1], delay=words[2], pi_end_sample=words[3:5],
               old=words[5:7], new=words[7:9], flags=words[9], ri_before=words[10], ri_after=words[11],
               pi_before=words[12:16], pi_end=words[16:20], pi_ack=words[20:24], sp_status=words[24],
               sp_pc=words[25], sp_mem=words[26], sp_dram=words[27], sp_word=words[28:30], local_word=words[30],
               mi_at_return=words[31], mi_before_ack=words[32], cause_after_ack=words[33], mismatch=words[34],
               bank=t[:3], prime=t[3:6], pi=pi, pi_stamp_after=t[9], release=release,
               release_stamp_after=t[13], tap=tap, close=close, value=t[20], irq=t[21:23], cause=t[23])
    if row["flags"] & 3:
        return row

    # The programmed WR_LEN slot is ten CPU clocks after the first
    # Count tap. Each single Count timestamp spans either Count half.
    def clock(stamps, slot):
        return 2 * delta(stamps[0], pi[0]) + half(stamps) - half(pi) + slot - 10

    def interval(lo, hi):
        return [2 * delta(lo, pi[0]) - half(pi) - 10 if lo else None,
                2 * delta(hi, pi[0]) - half(pi) - 9]

    row["bank_window"] = interval(t[0], t[1])
    row["prime_window"] = interval(t[3], t[5])
    row["clock_release"] = clock(release, 10)
    row["clock_tap"] = clock(tap, 11) if row["probe"] != IRQ_ONLY else None
    row["clock_close"] = clock(close, 0) if row["probe"] != IRQ_ONLY else None
    row["cause_window"] = interval(t[21], t[22])
    if row["role"] != SP:
        row["pi_done"] = (row["cause_window"] if row["role"] != DONOR and not row["rsp_tap"]
                          else interval(*row["pi_end_sample"]))
    if row["role"] != PI:
        # The scalar loop replaces three original NOP clocks. Its
        # instruction count gives a floor even if MMIO stalls it.
        loop_size = 3 if version == 1 else 4
        loops = (row["delay"] + loop_size - 1) // loop_size
        skipped = loop_size * loops - row["delay"]
        elapsed = (rsp_pc - rsp_entry) // 4 + 3 * loops - skipped - 3
        row["nominal_offer_floor"] = row["clock_release"] + 3 * elapsed // 2
    if row["role"] in (SP, PAIR):
        if row["sp_word"] == row["old"]:
            row["payload"] = "old"
        elif row["sp_word"] == row["new"]:
            row["payload"] = "new"
        else:
            row["payload"] = "mixed"
        if row["rsp_tap"]:
            values = {SP_GUARD: "local-guard", row["old"][0]: "old", row["new"][0]: "new"}
            row["local"] = values.get(row["local_word"], "invalid")
            row["local_publication"] = row["cause_window"]
    return row


def stage_key(row):
    return tuple(row[k] for k in ("bytes", "buffer", "crossed", "age", "phase"))


def physical_match(a, b):
    if a["clock_release"] != b["clock_release"] or a["ri_before"] != b["ri_before"]:
        return False
    return all(max(a[k][0], b[k][0]) <= min(a[k][1], b[k][1]) for k in ("bank_window", "prime_window"))


def difference(a, b):
    if a[0] is None or b[0] is None:
        return None
    return [a[0] - b[1], a[1] - b[0]]


def compare(rows):
    valid = [r for r in rows if "cause_window" in r]
    donors = {stage_key(r): r for r in valid if r["role"] == DONOR}
    dry = {(*stage_key(r), r["layout"]): r for r in valid
           if r["role"] == PAIR and r["probe"] == IRQ_ONLY and not r["rsp_tap"]}
    pi_only = {(*stage_key(r), r["probe"]): r for r in valid if r["role"] == PI}
    groups = defaultdict(list)
    comparisons, across_buffers, pi_compares = [], [], []
    for r in valid:
        stage = stage_key(r)
        donor = donors.get(stage)
        if r["role"] != PI and donor:
            r["donor_delivery"] = donor["cause_window"]
            r["donor_matched"] = physical_match(r, donor)
        if r["role"] == PAIR and (r["probe"] in (CART, STATUS) or r["rsp_tap"]):
            control = dry.get((*stage, r["layout"]))
            if control:
                comparisons.append(dict(stage=stage, layout=r["layout"], probe=r["probe"], rsp_tap=r["rsp_tap"],
                                        matched=physical_match(r, control), same_payload=r["sp_word"] == control["sp_word"],
                                        pi_done=r["pi_done"], dry_done=control["pi_done"]))
            solo = pi_only.get((*stage, r["probe"]))
            if solo:
                pi_compares.append(dict(stage=stage, layout=r["layout"], probe=r["probe"],
                                        matched=physical_match(r, solo) and r["clock_tap"] == solo["clock_tap"],
                                        opening=r["clock_tap"], value=r["value"], solo_value=solo["value"],
                                        cart_progress=r["value"] - r["cart"] if r["probe"] == CART else None,
                                        solo_cart_progress=solo["value"] - solo["cart"] if r["probe"] == CART else None,
                                        irq_shift=difference(r["pi_done"], solo["pi_done"])))
    for r in dry.values():
        stage = stage_key(r)
        groups[stage[:3] + (r["layout"], r["phase"])].append(r)
        disjoint = [dry.get((*stage, layout)) for layout in (1, 2)]
        if r["layout"] == 0:
            r["disjoint_matches"] = [
                dict(layout=d["layout"], matched=physical_match(r, d), payload=d["payload"],
                     irq_shift=difference(d["pi_done"], r["pi_done"])) for d in disjoint if d
            ]
        if r["bytes"] == 256 and r["layout"] == 0 and not r["buffer"]:
            next_buffer = dry.get((256, 1, r["crossed"], r["age"], r["phase"], r["layout"]))
            if next_buffer:
                across_buffers.append(dict(stage=stage, matched=physical_match(r, next_buffer),
                                           first=r["payload"], second=next_buffer["payload"],
                                           donor=r.get("donor_delivery")))
    stages = []
    for group, samples in sorted(groups.items()):
        old = [r for r in samples if r["payload"] == "old" and r.get("donor_matched")]
        new = [r for r in samples if r["payload"] == "new" and r.get("donor_matched")]
        last = max(old, key=lambda r: r["age"], default=None)
        first = min(new, key=lambda r: r["age"], default=None)
        stages.append(dict(group=group,
                           samples=[dict(age=r["age"], payload=r["payload"], donor=r.get("donor_delivery"),
                                         matched=r.get("donor_matched"), offer_floor=r["nominal_offer_floor"])
                                    for r in sorted(samples, key=lambda r: r["age"])],
                           last_old=last["donor_delivery"] if last else None,
                           first_new=first["donor_delivery"] if first else None))
    return dict(stages=stages, independent_observers=comparisons, two_buffer_controls=across_buffers,
                pi_progress_compares=pi_compares)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEAD.size:
        raise ValueError("Truncated PSH1 header")
    fields = ("magic version stride expected count flags profile elapsed origin asset cart dram code pi_offer "
              "sp_release cpu_tap live rsp_entry rsp_offer rsp_break beam vi_control v_start ri "
              "dom_lat dom_pwd dom_pgs dom_rls").split()
    head = dict(zip(fields, HEAD.unpack_from(data), strict=True))
    if ((head["magic"], head["stride"]) != (0x50534831, STRIDE) or head["version"] not in VISITS
            or head["profile"] not in (4, 5) or head["count"] > head["expected"]
            or len(data) != HEAD.size + head["count"] * STRIDE):
        raise ValueError("Invalid PSH1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4029, head["profile"], 0):
        raise ValueError("Incorrect PSH1 mailbox selection")
    rows = [decode_row(KEY.unpack_from(data, i), ROW.unpack_from(data, i + KEY.size),
                       head["rsp_offer"], head["rsp_entry"], head["version"])
            for i in range(HEAD.size, len(data), STRIDE)]
    return dict(header=head, rows=rows, evidence=compare(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest packet")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    h = p["header"]
    print(f"PSH1 {h['count']}/{h['expected']} visits, guest flags {h['flags']:#x}")
    return int(args.check and (h["count"] != VISITS[h["version"]] or h["count"] != h["expected"] or h["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
