"""Decode PBD1 PI transfer, one-shot IRQ and cursor observations."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">31I")
ROW = struct.Struct(">47I")
LENGTHS = (128, 136, 160, 192, 224, 248, 256, 384, 512, 1024, 1168, 2048, 4096)
KINDS = ("poll", "cause", "cart", "dram")
MASK = (1 << 32) - 1


def delta(after, before):
    return (after - before) & MASK


def order(full, version):
    polls, taps, cursors_per_kind = (1, 7, 6) if version == 1 else (2, 9, 13)
    cells = list(product(LENGTHS, range(2)))
    for visit in range(2):
        for length, prime in (reversed(cells) if visit else cells):
            yield from ((visit, length, prime, 0) for _ in range(polls))
            if full:
                yield from ((visit, length, prime, 1) for _ in range(taps))
                if length in (160, 1168):
                    cursors = (2, 3)
                    for kind in (reversed(cursors) if visit else cursors):
                        yield from ((visit, length, prime, kind) for _ in range(cursors_per_kind))


def decode_row(w):
    visit, length, prime, probe, row_flags = w[:5]
    stamps, issue_hi = w[13:16], w[16]
    issue_lo = stamps[2]
    half = delta(stamps[1], stamps[0]) - 1
    phase = ((2 * (issue_lo % 3) + half) % 6 if half in (0, 1)
             and delta(issue_lo, stamps[0]) == 4 else None)
    tap = None
    if probe:
        tap = dict(address=w[8], target=w[7], lo=w[17], hi=w[19], value=w[18],
                   age=(delta(w[17], issue_hi), delta(w[19], issue_lo)))
    irq_age = (delta(w[20], issue_hi) if w[20] != issue_lo else 0, delta(w[21], issue_lo))
    return dict(visit=visit, length=length, prime=prime, probe=KINDS[probe], flags=row_flags,
                     prime_read=(w[6], w[10], w[11], w[12]), issue_phase=phase,
                     phase_stamps=stamps, issue=(issue_lo, issue_hi), issue_width=delta(issue_hi, issue_lo),
                     irq=(w[20], w[21]), irq_age=irq_age, cause=w[22], tap=tap, ri=(w[9], w[43]),
                     start=w[23:27], terminal=w[27:31], receipt=w[31:38], settled=w[38:43],
                     mismatches=w[44], guards=w[45], payload_hash=w[46])


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PBD1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, full = h[:8]
    if (magic, stride) != (0x50424431, ROW.size) or version not in (1, 2) or full not in (0, 1):
        raise ValueError("Unknown PBD1 packet layout")
    schedule = list(order(full, version))
    if expected != len(schedule) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid PBD1 packet length")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, length, prime, probe, row_flags = w[:5]
        if (visit, length, prime, probe) != schedule[index]:
            raise ValueError(f"Unexpected PBD1 visit at row {index}")
        rows.append(decode_row(w))
    fields = ("asset", "source", "dest", "prime_same", "prime_other", "code", "offer", "poll",
              "cause_tap", "cursor_tap")
    return dict(zip(fields, h[8:18])) | dict(
        complete=complete, expected=expected, flags=flags, full=full, version=version, elapsed_count=elapsed,
        domain=h[18:22], initial=h[22:31], rows=rows)


def difference(later, earlier):
    return later[0]-earlier[1], later[1]-earlier[0]


def timing(data):
    groups = defaultdict(list)
    for row in data["rows"]:
        if not row["flags"]:
            groups[row["visit"], row["prime"], row["length"]].append(row)
    baseline = {}
    one_shot = []
    for key, rows in groups.items():
        held = min((r for r in rows if r["probe"] == "poll"), key=lambda r: r["irq_age"][1], default=None)
        if held is None:
            continue
        phase = held["issue_phase"]
        baseline[key] = held
        taps = [r for r in rows if r["probe"] == "cause" and r["issue_phase"] == phase]
        if taps:
            lower = max((r["tap"]["age"][0] for r in taps if not r["tap"]["value"] & 0x400), default=None)
            upper = min((r["tap"]["age"][1] for r in taps if r["tap"]["value"] & 0x400), default=None)
            one_shot.append(dict(visit=key[0], prime=key[1], length=key[2], phase=phase,
                                 clear_set=(lower, upper), split=(lower is not None and
                                 upper is not None and lower > upper), poll=held["irq_age"]))
    # The C3 control measures 23 RCP clocks per halfword. A Count tick is
    # four thirds of an RCP clock, so 8 times the Count wire basis is
    # 69 per byte. Keep exact eighths of Count in the residual.
    pairs = []
    for key, row in baseline.items():
        v, p, b = key
        for what, previous in (("from 128 bytes", (v, p, 128)), ("previous length", (v, p, LENGTHS[LENGTHS.index(b)-1])),
                               ("other minus same page", (v, 0, b))):
            if (what == "other minus same page" and not p) or (what != "other minus same page" and b == 128):
                continue
            reference = baseline.get(previous)
            if reference is None or reference["issue_phase"] != row["issue_phase"]:
                continue
            count = difference(row["irq_age"], reference["irq_age"])
            wire = 69 * (b - reference["length"])
            pairs.append(dict(visit=v, prime=p, length=b, reference=reference["length"], type=what,
                              count=count, residual_eighths=tuple(8*t-wire for t in count),
                              equal_ri=row["ri"] == reference["ri"], phase=row["issue_phase"]))
    fits = []
    for v, p in product(range(2), repeat=2):
        first = baseline.get((v, p, 128))
        entire = baseline.get((v, p, 512))
        if first is None or entire is None or first["issue_phase"] != entire["issue_phase"]:
            continue
        a, b = first["irq_age"], entire["irq_age"]
        full_step = difference(b, a)
        drams = tuple(t - 3 * 1104 for t in full_step)
        intercept = (4*a[0]-b[1], 4*a[1]-b[0])
        tails = {}
        for length in LENGTHS[1:6]:
            tail = baseline.get((v, p, length))
            if tail is None or tail["issue_phase"] != first["issue_phase"]:
                continue
            lo, hi = tail["irq_age"]
            wire_adjustment = 24 * 1104 - 207 * (length - 128)
            tails[length] = (24*lo - 16*a[1] - 8*b[1] + wire_adjustment,
                             24*hi - 16*a[0] - 8*b[0] + wire_adjustment)
        fits.append(dict(visit=v, prime=p, full_step_thirds=full_step,
                         beyond_wire_thirds=drams, intercept_thirds=intercept,
                         tail_residual_twenty_fourths=tails))
    return dict(one_shot=one_shot, pairs=pairs, fits=fits)


def summarize(path, data, details):
    print(f"{path}: {data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
          f"{data['elapsed_count'] / 46875:.3f} ms")
    print(f"ROM {data['source']:#010x}, DRAM {data['dest']:#08x}, offer PC {data['offer']:#010x}")
    for r in data["rows"]:
        if r["probe"] == "poll":
            print(f"  visit {r['visit']} prime {r['prime']} {r['length']:4} B "
                  f"IRQ {r['irq_age'][0]:5}..{r['irq_age'][1]:5} Count phase {r['issue_phase']} "
                  f"RI {r['ri'][0]:08x}/{r['ri'][1]:08x} flags {r['flags']:#x}")
    sides = [r for r in details["one_shot"] if all(x is not None for x in r["clear_set"])]
    print(f"{len(sides)}/{len(details['one_shot'])} one-shot intervals have both endpoints, "
          f"{sum(r['split'] for r in sides)} split across independent visits")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        details = timing(data)
        if args.json:
            print(json.dumps(dict(path=str(path), **data, **details)))
        else:
            summarize(path, data, details)


if __name__ == "__main__":
    main()
