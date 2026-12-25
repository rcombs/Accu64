"""Decode the #559 SWS1 direct-write error and WR64B state capture."""

import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s28I")
ROWS = {1: Struct(">66I"), 2: Struct(">66I"), 3: Struct(">80I")}
PROFILES = (0x3C, 0x40)
GAPS = (0, 8, 24, 48, 96, 192, 512)
V2_GAPS = (*GAPS, 832, 880, 904, 928, 952, 976, 1024, 1120)
MODES = ("sham", "write", "single", "spaced", "pair")


def count_delta(new, old):
    return (new - old + 0x80000000) % 0x100000000 - 0x80000000


def plan(profile, version):
    phases = [(cell % 2, 192 + 8 * (cell // 2)) for cell in range(12)]
    reverse = profile == PROFILES[1]
    first = phases[::-1] if reverse else phases
    gaps = V2_GAPS if version >= 2 else GAPS
    if reverse:
        gaps = gaps[::-1]
    return first + [(2, 0), (3, 0), (4, GAPS[reverse])] + [(4, gap) for gap in gaps] + first[::-1]


def sample(words):
    return dict(lo=words[0], hi=words[1], status=words[2], mi=words[3])


def finish(words):
    return dict(pending=sample(words[:4]), ack=sample(words[4:]))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "SWS1"):
            raise ValueError("Expected an SWS1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWS1 header")
    h = HEADER.unpack_from(raw)
    magic, version, profile, complete, flags, code, stride, kick = h[:8]
    expected = plan(profile, version)
    layout = ROWS.get(version)
    if (magic != b"SWS1" or not layout or profile not in PROFILES or stride != layout.size or
            complete > len(expected) or len(raw) != HEADER.size + complete * layout.size or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect SWS1 layout or selection")
    rows = []
    for index, w in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        mode, gate, failed, wrong = w[:4]
        if (mode, gate) != expected[index]:
            raise ValueError(f"Incorrect SWS1 plan at row {index}")
        direct = dict(first=w[8:11], early=w[11], second=w[12:15], late=w[15], mi=w[16],
                      words=w[33:35], first_finish=finish(w[17:25]), second_finish=finish(w[25:33]))
        offer = w[36:38]
        train = [
            dict(lo=lo, hi=hi, age=(count_delta(lo, offer[1]), count_delta(hi, offer[0])), status=status)
            for lo, hi, status in zip(w[38:46], w[39:46], w[46:53])
        ]
        terminal = 55 if version == 3 else 53
        row = dict(mode=MODES[mode], gate=gate, failed=failed, wrong=wrong, before=sample(w[4:8]),
                   direct=direct, reference=w[35], offer=offer, train=train, wr=finish(w[terminal:terminal + 8]),
                   quiet=sample(w[terminal + 8:terminal + 12]), dram=w[terminal + 12])
        if version == 3:
            row["ready"], row["guard_open"] = w[53:55]
            row["refresh"] = [
                dict(lo=w[i], hi=w[i + 4], old=w[i + 2], new=w[i + 5])
                for i in (68, 74)
            ]
        rows.append(row)
    return dict(mailbox=mailbox, version=version, profile=profile, complete=complete, flags=flags, code=code, kick=kick,
                initial=sample(h[8:12]), write_error=sample(h[12:16]), dwell=sample(h[16:20]),
                read=finish(h[20:28]), read_wrong=h[28], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        rows = packet["rows"]
        mailbox = packet["mailbox"]
        result = mailbox and mailbox["result"]
        expected = len(plan(packet["profile"], packet["version"]))
        print(f"SWS1 /{packet['profile']:#04x} {len(rows)}/{expected}, "
              f"flags {packet['flags']:#x}, guest {result}")
        print("initial / STATUS=8 / dwell / RD64B ACK:",
              *(f"{s['status']:#05x}" for s in (
                  packet["initial"], packet["write_error"], packet["dwell"], packet["read"]["ack"])))
        for mode in ("sham", "write", "single", "spaced", "pair"):
            subset = [r for r in rows if r["mode"] == mode]
            hist = Counter(s["status"] for r in subset for s in r["train"])
            print(mode, "WR64B samples", {f"{k:#05x}": v for k, v in sorted(hist.items())})
        for r in rows:
            phases = [f"{s['status']:03x}@{s['age'][0]}..{s['age'][1]}" for s in r["train"]]
            d = r["direct"]
            gap = tuple(count_delta(stamp, d["first"][0]) for stamp in d["second"][:2]) if d["second"][0] else ()
            refresh = r.get("refresh")
            bank_age = (f"bank={count_delta(r['guard_open'], refresh[1]['hi'])}.."
                        f"{count_delta(r['train'][-1]['hi'], refresh[1]['lo'])} "
                        f"ready={count_delta(r['ready'], refresh[1]['hi'])}" if refresh else "")
            print(r["mode"], r["gate"], "flags", f"{r['failed']:02x}", "before", f"{r['before']['status']:03x}",
                  "direct", f"{d['early']:03x}/{d['late']:03x}", gap,
                  f"guard={d['words'][1]:08x}", "train", *phases,
                  "pending/ack", f"{r['wr']['pending']['status']:03x}/{r['wr']['ack']['status']:03x}",
                  "quiet", f"{r['quiet']['status']:03x}", bank_age)
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.check and (packet["flags"] or len(rows) != expected or
                           not result or result[0] not in (1, 3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("SWS1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
