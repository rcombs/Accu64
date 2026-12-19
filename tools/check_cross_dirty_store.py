#!/usr/bin/env python3
"""Decode XDS1 and XFU1 SW/LW timing and ordered dirty-eviction witnesses."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import ERRORS, decode as decode_mailbox

HEADER = struct.Struct(">35I")
ROW = struct.Struct(">56I")
FORMS = ("first", "pair", "train")
STIMULI = ("quiet", "gap-store", "walkers", "live-ai", "alu", "use",
           "same+4", "same+8", "independent-base", "loaded-base")
IDS = {0x58445331: 2439, 0x58465531: 2441}
PLACES = ("same-region", "across-2mib")


def diff(end, start):
    return (end - start) & 0xffffffff


def decode(data):
    mailbox_id = None
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        mailbox_id = mailbox["id"]
        if mailbox_id not in IDS.values() or mailbox["parameter"]:
            raise ValueError("expected a #2439 or #2441 mailbox at parameter zero")
        if mailbox["status"]:
            raise ValueError(ERRORS.get(mailbox["status"], f"mailbox status {mailbox['status']}"))
    if len(data) < HEADER.size:
        raise ValueError("truncated XDS1 header")
    (magic, version, stride, count, done, flags, elapsed, expansion, code, store, hit, a, near, far,
     walk0, walk1, stack, origin, h_after, ri_after, busy_after, *video) = HEADER.unpack_from(data)
    if magic not in IDS or (version, stride) != (1, ROW.size):
        raise ValueError("unrecognized XDS1 packet layout")
    if mailbox_id is not None and IDS[magic] != mailbox_id:
        raise ValueError("mailbox ID does not match the packet")
    if len(data) != HEADER.size + done * stride or done > count:
        raise ValueError("inconsistent XDS1 row count")
    rows = []
    for row in ROW.iter_unpack(data[HEADER.size:]):
        visit, form, gap, dirty, stimulus, place, bad, clocks, beam_after = row[:9]
        valid_stimulus = stimulus < 4 if IDS[magic] == 2439 else stimulus == 0 or 4 <= stimulus < len(STIMULI)
        if form >= len(FORMS) or not valid_stimulus or place >= len(PLACES):
            raise ValueError("invalid XDS1 treatment")
        (b, line, phase, origin_tick, dirty_seed, iterations, *live) = row[21:]
        edge, beam = live[:2], live[2:4]
        stamps = live[12:18]
        rows.append(dict(
            visit=visit, form=FORMS[form], gap=gap, dirty=bool(dirty), stimulus=STIMULI[stimulus],
            place=PLACES[place], flags=bad, clocks=clocks, beam_after=beam_after,
            ri=row[9:11], ai_len=row[11:13], ai_status=row[13:15],
            backing_preflush=row[15:18], backing_postflush=row[18:21], b=b, line=line,
            phase=phase, origin=origin_tick, dirty_seed=dirty_seed, iterations=iterations,
            edge=edge, beam=beam, seed=live[4:6], pretag=live[6:8],
            walker_count=live[8:10], walker_value=live[10:12], stamps=stamps,
            opening=(diff(stamps[2], edge[1]), diff(stamps[2], edge[0])),
            open_half=diff(stamps[1], stamps[0]) - 1, close_half=diff(stamps[4], stamps[3]) - 1,
            reads=live[18:20], errors=live[20], posttag=live[21:23],
            ordered=live[23], saved_tag=live[24:26], backing_worker=live[26:29],
            store_pc=store, load_pc=None if form == 0 else store + 4 * (1 + gap),
        ))
    return dict(count=count, done=done, flags=flags, elapsed=elapsed, expansion=bool(expansion),
                code=code, store=store, hit=hit, a=a, b=(near, far), walkers=(walk0, walk1),
                stack=stack, origin=origin, h_after=h_after, ri_after=ri_after, busy_after=busy_after,
                video=video, rows=rows)


def summarize(packet):
    print(f"{packet['done']}/{packet['count']} visits, flags 0x{packet['flags']:x}, "
          f"{packet['elapsed']} Count through cleanup")
    groups = {}
    for r in packet["rows"]:
        if r["flags"]:
            print("invalid visit", r["visit"], r["form"], r["place"], r["stimulus"],
                  r["dirty"], r["gap"], r["phase"], f"0x{r['flags']:x}")
        key = r["form"], r["place"], r["stimulus"], r["dirty"], r["gap"]
        groups.setdefault(key, []).append(r["clocks"])
    for (form, place, stimulus, dirty, gap), clocks in groups.items():
        values = " ".join(map(str, sorted(set(clocks))))
        print(f"{form:5} {place:12} {stimulus:9} dirty={int(dirty)} gap={gap:2}  {values}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except ValueError as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        summarize(packet)
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
