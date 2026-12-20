"""Decode BVR1 BANK brackets, six CPU misses and SP source publication."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">30I")
ROW = struct.Struct(">209I")
BANK = 1 << 16
OLD, NEW, GUARD = 0x27C50040, 0xD9120050, 0xFC39A715
OFFSETS = (-768, -360, -336, -312, -288, -264, -240, -228,
           -216, -204, -192, -180, -168, -156, -144, 96)
DEFAULT = tuple(OFFSETS[i] for i in (0, 3, 9, 11))
DENSE = tuple(OFFSETS[i] for i in (0, 3, 4, 9, 11))
ARMS = ("dirty donor", "DMA off", "dirty disjoint", "SP only")


def rel(stamp, origin):
    return (stamp - origin + 2**31) % 2**32 - 2**31


def edge(words):
    return dict(count=words[:2], ri=words[2])


def project(pre, post, period):
    """Intersect RFH1-style Count brackets projected to the swept edge."""
    anchor = pre[-1]["count"][1]
    lo, hi, prior = -2**31, 2**31 - 1, -2**31
    indices = []
    previous = None
    for sample in (*pre, *post):
        end = rel(sample["count"][1], anchor)
        index = (end + period // 2) // period
        indices.append(index)
        if index <= prior or (previous is not None and sample["ri"] ^ previous != BANK):
            return None, indices
        previous = sample["ri"]
        prior = index
        steps = 1 - index
        margin = 2 * abs(steps)
        lo = max(lo, rel(sample["count"][0], anchor) + steps * period - margin)
        hi = min(hi, end + steps * period + margin)
    return (None if lo > hi else (lo, hi)), indices


def age(stamp, anchor, phase):
    return (rel(stamp, anchor) - phase[1], rel(stamp, anchor) - phase[0]) if phase is not None else None


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2474, 0, "BVR1"):
            raise ValueError("Expected the #2474 BVR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated BVR1 packet")
    h = HEADER.unpack_from(raw)
    magic, version, stride, expected, complete, flags, elapsed, profile = h[:8]
    if (magic, version, stride) != (0x42565231, 1, ROW.size) or profile not in (0, 1, 2):
        raise ValueError("Unknown BVR1 profile or row size")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError("BVR1 mailbox profile mismatch")
    period = h[22]
    delays = (176,) if profile == 2 else (168,)
    offsets = OFFSETS if profile else DENSE if expected == 80 else DEFAULT
    cells = list(product(delays, offsets, range(2), range(len(ARMS))))
    order = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid BVR1 packet length")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, delay, arm, row_flags = w[:4]
        offset, polarity = rel(w[4], 0), w[5]
        if (visit, delay, offset, polarity, arm) != order[i]:
            raise ValueError(f"Unexpected BVR1 visit {i}")
        pre = [edge(w[j:j + 3]) for j in (9, 12, 15)]
        post = [edge(w[j:j + 3]) for j in (21, 24)]
        phase, steps = project(pre, post, period) if w[29] == 7 else (None, [])
        anchor = pre[-1]["count"][1]
        release, irq = w[30:32], w[27:29]
        loads = () if arm == 3 else tuple(w[j:j + 2] for j in range(32, 44, 2))
        copied = w[129:209]
        rows.append(dict(
            visit=visit, delay=delay, arm=arm, offset=offset, polarity=polarity, flags=row_flags,
            parked=bool(w[6]), gate=w[7], initial=w[8], pre=pre, first_post=edge(w[18:21]),
            post=post, steps=steps, stage=w[29], phase=phase, release=release, irq=irq,
            release_age=age(release[0], anchor, phase), irq_age=age(irq[1], anchor, phase),
            irq_from_release=(rel(irq[0], release[1]), rel(irq[1], release[0])),
            loads=loads, load_open=[age(a, anchor, phase) for a, _ in loads],
            load_close=[age(b, anchor, phase) for _, b in loads], durations=[rel(b, a) for a, b in loads],
            total=rel(loads[-1][1], loads[0][0]) if loads else None, loaded_xor=w[44], quiet=w[45],
            issue=w[46:48], drain=w[48:50], raw_sp=w[50:52], ack=w[52:54],
            statuses=w[54:56], raw_mi=w[56], ack_mi=w[57], pc=w[58],
            busy_first=w[59], busy_count=w[60], rsp_cursors=w[61:64], cpu_cursors=w[64:67],
            rdlen_instruction=w[67], guard_errors=w[68], before_tag=w[69:75], after_tag=w[75:81],
            donor=w[81:105], other=w[105:129], copied=copied,
            new_bytes=4 * sum(value == NEW + j for j, value in enumerate(copied)) if arm != 1 else None,
        ))
    keys = ("source", "demand", "other", "local", "bytes", "rsp_delay", "sp_offer", "sp_break",
            "cpu_code", "cpu_release", "cpu_load", "cpu_stack", "solo_release", "original_code", "period")
    return dict(zip(keys, h[8:23])) | dict(mailbox=mailbox, complete=complete, expected=expected,
        flags=flags, elapsed_count=elapsed, profile=profile, video=h[23:28], ri=h[28:30], rows=rows)


def overlap(a, b):
    if a is None or b is None:
        return None
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return (lo, hi) if lo <= hi else None


def differences(row, control):
    match = overlap(row["release_age"], control["release_age"])
    if match is None:
        return None
    return dict(
        release_age=match,
        load_duration=[x - y for x, y in zip(row["durations"], control["durations"])],
        total=row["total"] - control["total"] if row["total"] is not None and control["total"] is not None else None,
        busy_count=row["busy_count"] - control["busy_count"],
        irq=(row["irq_from_release"][0] - control["irq_from_release"][1],
             row["irq_from_release"][1] - control["irq_from_release"][0]),
        new_bytes=row["new_bytes"], control_bytes=control["new_bytes"],
    )


def comparisons(packet):
    def key(r):
        return r["visit"], r["delay"], r["offset"], r["polarity"]
    loc = {(*key(r), r["arm"]): r for r in packet["rows"]}
    pairs = []
    for row in packet["rows"]:
        if row["arm"]:
            continue
        for arm in range(1, len(ARMS)):
            other = loc.get((*key(row), arm))
            if other is not None and (diff := differences(row, other)) is not None:
                pairs.append(dict(zip(("visit", "delay", "offset", "polarity"), key(row))) |
                             dict(control=ARMS[arm], **diff))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        p = decode(path.read_bytes())
        pairs = comparisons(p)
        if args.json:
            print(json.dumps(dict(path=str(path), **p, paired=pairs)))
            continue
        print(f"{path}: {p['complete']}/{p['expected']} flags={p['flags']:#x} "
              f"elapsed={p['elapsed_count'] / 46875:.1f} ms")
        print(f"{sum(r['phase'] is not None for r in p['rows'])} witnessed/projected phases, {len(pairs)} pairs")
        for offset in sorted({r["offset"] for r in p["rows"]}):
            first = [r for r in p["rows"] if r["offset"] == offset and r["arm"] == 0 and r["loads"]]
            solo = [r for r in p["rows"] if r["offset"] == offset and r["arm"] == 3]
            if first:
                print(f"{offset:5}: loads {[(min(a), max(a)) for a in zip(*(r['durations'] for r in first))]}, "
                      f"copied-new {sorted({r['new_bytes'] for r in first})}, "
                      f"solo IRQ {[(min(a), max(a)) for a in zip(*(r['irq_from_release'] for r in solo))]}")
        print(f"flags by arm: {[sorted({r['flags'] for r in p['rows'] if r['arm'] == arm}) for arm in range(len(ARMS))]}")


if __name__ == "__main__":
    main()
