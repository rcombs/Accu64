#!/usr/bin/env python3
"""Decode PI publication and the independently sampled SP and DPC versions."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

ID = 4130
PACKETS = {b"RVO1": (ID, 3, (2,)), b"RVP1": (4131, 6, (2, 4, 6))}
HEADER = Struct(">4s24I")
ROW = Struct(">3Hb9B51I")
HEADER_KEYS = (
    "magic", "version", "stride", "profile", "planned", "count", "flags", "origin", "elapsed",
    "asset", "cart0", "cart1", "pi_pc", "sp_pc", "dp_pc", "rsp_offer", "rsp_marker",
    "vi_control", "vi_h_start", "vi_v_start", "ri", "latency", "pulse", "page", "release",
)
COLORS = (0x07C107C1, 0x003F003F)
VERSIONS = ("any", "old", "new", "parked")
LAYOUTS = ("shared", "same-row", "disjoint")
MODES = ("calibration", "crossover", "pi-only-word", "end-sham")
PI, SP, DP = 1, 2, 4


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def parse(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated RVO1 packet")
    h = dict(zip(HEADER_KEYS, HEADER.unpack_from(raw), strict=True))
    if h["magic"] not in PACKETS:
        raise ValueError("invalid PI version packet magic")
    test_id, last_profile, reverse_profiles = PACKETS[h["magic"]]
    latest = test_id == ID and h["version"] == 3
    profile = h["profile"]
    if (h["stride"] != ROW.size or (not latest and h["version"] not in (1, 2))
            or profile > (9 if latest else last_profile) or h["count"] > h["planned"]
            or len(raw) != HEADER.size + h["planned"] * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"]) != (test_id, profile)):
        raise ValueError("invalid PI version packet header or mailbox")
    h["magic"] = h["magic"].decode("ascii")
    h["phase_offset"] = (profile - 4) // 2 if latest and profile >= 4 else 0
    h["bank_delay"] = 63 if latest and profile in (4, 5) else 0
    reverse = profile in reverse_profiles or (latest and profile >= 4 and profile % 2 == 1)
    rows = []
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        chronological = h["planned"] - 1 - i if reverse else i
        if chronological >= h["count"]:
            continue
        pi_age, dp_age, tap_age, half, mask, layout, swap, cohort, want_sp, want_dp, placement, want_cpu, _ = r[:13]
        if (half not in (-1, 0) or mask & ~7 or layout >= len(LAYOUTS) or swap >= len(COLORS)
                or cohort >= len(MODES) or max(want_sp, want_dp, want_cpu) >= len(VERSIONS)):
            raise ValueError(f"invalid RVO1 visit {i}")
        t = r[13:45]
        list_start, writer, source, op, sp_color, final_op, backing, color, control, *rest = r[45:]
        open_count = t[5]
        version = {COLORS[swap]: "old", COLORS[swap ^ 1]: "new"}
        sp = version.get(sp_color, "invalid") if mask & SP else "parked"
        dp = version.get(color, "invalid") if mask & DP else "parked"
        if h["version"] == 1:
            placement = int(list_start == 0x1D1A00)
        if placement > 1 or list_start != 0x1D1800 + placement * 0x200:
            if not rest[9]:
                raise ValueError(f"RVO1 row {i} disagrees with its scheduled command address")
        order = None
        if layout == 0 and mask == PI | SP | DP:
            if (sp, dp) == ("old", "new"):
                order = "SP sample, PI publication, DPC sample"
            elif (sp, dp) == ("new", "old"):
                order = "DPC sample, PI publication, SP sample"
        rows.append(dict(
            index=i, pi_age=pi_age, dp_age=dp_age, tap_age=tap_age, half=half, mask=mask,
            layout=LAYOUTS[layout], swap=swap, mode=MODES[cohort], placement=placement,
            expect_sp=VERSIONS[want_sp], expect_dp=VERSIONS[want_dp], expect_cpu=VERSIONS[want_cpu],
            list=list_start, writer=writer, source=source,
            bank=list(t[:3]), opening=list(t[3:6]), pi=list(t[6:8]), sp_release=list(t[8:10]),
            dpc=list(t[10:12]), cpu=list(t[12:14]), cpu_word=t[14], marker=list(t[15:17]),
            retire=list(t[17:19]), settled_state=list(t[19:23]), probe=list(t[23:25]),
            settled_word=t[25], ri_end=t[26], prime=t[27], halves=list(t[28:32]),
            dpc_issue_cpu_clock=2 * delta(t[10], open_count) + 5 + half,
            sp_words=[op, sp_color], backing=[final_op, backing], color=color, control_color=control,
            pixel_guards=rest[:3], sp_cursor=rest[3], pi_cursors=rest[4:6],
            pending=rest[6], audit_irq=rest[7], ack=rest[8], flags=rest[9],
            sp_version=sp, dp_version=dp, sample_order=order,
        ))
    return h, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.packet.read_bytes())
        print(json.dumps(dict(header=header, rows=rows, mailbox=mailbox), indent=2))
        if args.check and (header["flags"] or not rows or len(rows) != header["planned"]
                           or any(r["flags"] for r in rows) or not mailbox or mailbox["status"]
                           or mailbox["result"] != [1, 0, 0, 0]):
            raise ValueError("RVO1 scope failed")
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
