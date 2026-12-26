#!/usr/bin/env python3
"""Decode #2497 RSA1 BANK calibration and matched RAM visits."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode

HEADER = Struct(">71I")
ROW = Struct(">IIIi12I")
ROW_V2 = Struct(">IIIi18I")
WARMUP = Struct(">6I")
WITNESS_LEAD, WITNESS_LAG, WITNESS_WIDTH = 1120, 640, 96
PERIOD = 3944
BANK = 0x10000
SCALE = 4096
FIT_CAPACITY = 768
ANCHOR_PAD = 2
TRAIN_PAD = 3
HOLDOUT_PAD = 2
ISSUE_SLOT = 9
TRAIN, WITHHELD, SHAM, SAME, DISPLACED, REMOTE = range(6)
NAMES = ("train", "withheld", "sham", "same", "displaced", "remote")
QUIET_EARLY, HELD_START, HELD_END, QUIET_LATE = -24, 12, 52, 94
RELEASE_MIN, RELEASE_MAX = 62, 86


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def signed_divide(numerator, denominator):
    """Match the ROM's signed division toward zero."""
    magnitude = abs(numerator) // denominator
    return -magnitude if numerator < 0 else magnitude


@dataclass(frozen=True)
class Visit:
    index: int
    line: int
    arm: int
    bank: int
    offset: int
    goal: int
    half: int
    stamps: tuple[int, ...]
    value: int
    prime: int
    prime_lo: int
    prime_hi: int
    dpc_origin: int
    witnesses: tuple[int, ...] = ()

    @property
    def edge(self):
        return not self.witnesses or bool((self.witnesses[2] ^ self.witnesses[5]) & BANK)

    def check_witnesses(self, ri):
        if not self.witnesses:
            return
        before_lo, before_hi, before, after_lo, after_hi, after = self.witnesses
        opening = self.goal - ((self.offset - ISSUE_SLOT) >> 1)
        if (before & ~BANK != ri & ~BANK or after & ~BANK != ri & ~BANK
                or bool(before & BANK) == self.bank
                or not 0 <= delta(before_lo, opening - WITNESS_LEAD)
                <= delta(before_hi, opening - WITNESS_LEAD) <= WITNESS_WIDTH
                or not 0 <= delta(after_lo, opening + WITNESS_LAG)
                <= delta(after_hi, opening + WITNESS_LAG) <= WITNESS_WIDTH):
            raise ValueError(f"row {self.index} has invalid local BANK witnesses")

    @property
    def phase(self):
        return (2 * ((self.stamps[0] - self.dpc_origin) & 0xffffffff)
                + self.half + ISSUE_SLOT) % 6

    @property
    def residue(self):
        return self.phase % 3

    @property
    def new(self):
        return bool(self.value & BANK) == self.bank

    @property
    def clocks(self):
        a, b, c, d, e, f = self.stamps
        if a != self.goal or delta(b, a) != 1 + self.half or delta(c, b) != 3 - self.half:
            raise ValueError(f"row {self.index} has an invalid opening bracket")
        close_half = delta(e, d) - 1
        if not 0 <= close_half <= 1 or delta(f, e) != 2 - close_half:
            raise ValueError(f"row {self.index} has an invalid closing bracket")
        return 2 * delta(d, c) + close_half - self.half

    @property
    def quiet(self):
        if self.arm == SHAM:
            return 3
        if self.arm == SAME:
            return 36 - (self.residue == 2)
        return 43 + (self.residue == 1)

    def offer(self, drift):
        return self.offset * SCALE - self.line * drift


def read(path, *, include_warmups=False):
    data = path.read_bytes()
    if data[:4] == MAILBOX_MAGIC:
        _, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated RSA1 packet")
    header = HEADER.unpack_from(data)
    row = {1: ROW, 2: ROW_V2, 3: ROW_V2}.get(header[1])
    rows_end = HEADER.size + header[5] * header[2]
    footer_size = 2 * WARMUP.size if header[1] == 3 else 0
    if (header[0] != 0x52534131 or row is None or header[2] != row.size
            or len(data) != rows_end + footer_size):
        raise ValueError("invalid RSA1 packet header")
    visits = [Visit(i, *r[:6], r[6:12], *r[12:16], header[10], r[16:])
              for i, r in enumerate(row.iter_unpack(data[HEADER.size:rows_end]))]
    anchors = [header[i:i + 6] for i in range(23, len(header), 6)]
    if include_warmups:
        return header, anchors, visits, tuple(WARMUP.iter_unpack(data[rows_end:]))
    return header, anchors, visits


def clock_anchors(anchors, last_line, version=1):
    center = (anchors[3][0] + delta(anchors[3][4], anchors[3][0]) // 2) & 0xffffffff
    bank_zero = bool(anchors[3][5] & BANK)
    limits = []
    for index, anchor in enumerate(anchors):
        old_lo, _, old, _, new_hi, new = anchor
        since = delta(new_hi, center)
        if version == 1:
            line = index - 3 if index < 4 else (2 * since + PERIOD // 2) // PERIOD
            valid = not (index == 4 and not last_line <= line <= last_line + 2
                         or index > 4 and line != limits[-1][0] + 1
                         or bool(new & BANK) != ((bank_zero ^ line) & 1))
        else:
            rounding = -PERIOD // 2 if since < 0 else PERIOD // 2
            line = signed_divide(2 * since + rounding, PERIOD)
            valid = (not index or line > limits[-1][0]) and (index != 4 or line > last_line)
        if not valid or not (new ^ old) & BANK:
            raise ValueError(f"unmatched BANK anchor at line {line}")
        lo = (2 * delta(old_lo, center) - line * PERIOD - ANCHOR_PAD) * SCALE
        hi = (2 * since - line * PERIOD + ANCHOR_PAD) * SCALE
        limits.append((line, lo, hi))
    return limits


def drift_bounds(limits):
    """Intersect every constraint on drift arising from a pair of epochs."""
    if len(limits) < 2:
        return None
    low, high = None, None
    for i, (left_line, left_lo, left_hi) in enumerate(limits):
        for right_line, right_lo, right_hi in limits[i + 1:]:
            span = right_line - left_line
            if span <= 0:
                return None
            lower = -((left_hi - right_lo) // span)
            upper = (right_hi - left_lo) // span
            low = lower if low is None else max(low, lower)
            high = upper if high is None else min(high, upper)
    if low < -SCALE or high > SCALE or low > high or high - low >= FIT_CAPACITY:
        return None
    return low, high


def fit(limits, visits):
    """Use only pre/post anchors and the training probes."""
    bounds = drift_bounds(limits)
    return fit_models(limits, visits, range(bounds[0], bounds[1] + 1)) if bounds else []


def fit_models(limits, visits, drifts):
    groups = {(bank, residue): [] for bank in range(2) for residue in range(3)}
    for visit in visits:
        if visit.arm == TRAIN and visit.edge:
            groups[visit.bank, visit.residue].append(visit)
    models = []
    for drift in drifts:
        epoch_lo = max(lo - line * drift for line, lo, _ in limits)
        epoch_hi = min(hi - line * drift for line, _, hi in limits)
        if epoch_lo > epoch_hi:
            continue
        cuts = {}
        for group, training in groups.items():
            old = [v.offer(drift) for v in training if not v.new]
            new = [v.offer(drift) for v in training if v.new]
            if not old or not new:
                break
            lo = max(epoch_lo - 24 * SCALE, max(old) - TRAIN_PAD * SCALE)
            hi = min(epoch_hi + 24 * SCALE, min(new) + TRAIN_PAD * SCALE)
            if lo > hi:
                break
            cuts[group] = lo, hi
        if len(cuts) == len(groups):
            models.append((drift, cuts))
    return models


def age(models, visit):
    group = visit.bank, visit.residue
    pairs = [(visit.offer(drift) - cuts[group][1], visit.offer(drift) - cuts[group][0])
             for drift, cuts in models]
    return min(lo for lo, _ in pairs), max(hi for _, hi in pairs)


def classify(visit, lo, hi):
    if visit.arm <= WITHHELD and not visit.edge:
        return "mismatch" if visit.new else "no transition"
    if visit.arm == TRAIN:
        return "training"
    if visit.arm == WITHHELD:
        if lo > HOLDOUT_PAD * SCALE:
            return "new" if visit.new else "mismatch"
        if hi < -HOLDOUT_PAD * SCALE:
            return "old" if not visit.new else "mismatch"
        return "straddler"
    if hi <= QUIET_EARLY * SCALE:
        return "before"
    if lo >= QUIET_LATE * SCALE:
        return "after"
    if visit.edge and lo >= HELD_START * SCALE and hi <= HELD_END * SCALE:
        return "held"
    return "observed"


def anchor_width(anchor):
    """Return old-to-new, old read, inter-read gap and new read in CPU clocks."""
    old_lo, old_hi, _, new_lo, new_hi, _ = anchor
    return tuple(2 * delta(end, start) for end, start in
                 ((new_hi, old_lo), (old_hi, old_lo), (new_lo, old_hi), (new_hi, new_lo)))


def summarize(header, anchors, visits, show_rows, warmups=()):
    print(f"RSA1 /{header[3]:02x} {header[5]}/{header[4]} flags={header[6]:#x} "
          f"Count={header[7]} issue={header[9]:#010x} DPC origin={header[10]:#010x}")
    if header[6] & 31 or not visits or header[5] != header[4]:
        for visit in visits[-3:]:
            print(visit)
        return False

    for visit in visits:
        visit.check_witnesses(header[11])
    limits = clock_anchors(anchors, visits[-1].line, header[1])
    for side, anchor in zip(("pre", "post"), warmups):
        total, old, gap, new = anchor_width(anchor)
        print(f"{side} warm-up: {total} clocks = old read {old} + gap {gap} + new read {new}")
    for (line, lo, hi), anchor in zip(limits, anchors):
        total, old, gap, new = anchor_width(anchor)
        print(f"Anchor {line:4d} {lo / SCALE:+.2f} to {hi / SCALE:+.2f} CPU clocks"
              f" ({total} = old read {old} + gap {gap} + new read {new})")
    models = fit(limits, visits)
    if not models:
        print("No BANK cutoff fit")
        return False
    print(f"Line period {PERIOD + models[0][0] / SCALE:.6f} to "
          f"{PERIOD + models[-1][0] / SCALE:.6f} CPU clocks")
    for bank, phase in sorted(models[0][1]):
        lo = min(cuts[bank, phase][0] for _, cuts in models)
        hi = max(cuts[bank, phase][1] for _, cuts in models)
        print(f"BANK {'rise' if bank else 'fall'} residue {phase} cutoff "
              f"{lo / SCALE:+.2f} to {hi / SCALE:+.2f} clocks at line zero")

    heldout = defaultdict(Counter)
    quiet = defaultdict(Counter)
    marked = defaultdict(set)
    edges = defaultdict(lambda: defaultdict(list))
    failures = []
    for visit in visits:
        lo, hi = age(models, visit)
        category = classify(visit, lo, hi)
        clocks = visit.clocks
        if category == "mismatch":
            failures.append(visit.index)
        if visit.arm == WITHHELD:
            heldout[visit.bank][category] += 1
        if visit.arm >= SHAM:
            excess = clocks - visit.quiet
            if visit.edge:
                marked[visit.bank, visit.arm].add(category)
            if category in ("before", "after"):
                quiet[NAMES[visit.arm], visit.residue, category][clocks] += 1
            if (visit.arm == SHAM and excess
                    or category in ("before", "after") and excess
                    or visit.arm != SHAM and category == "held"
                    and (excess <= 0 or lo + excess * SCALE > RELEASE_MAX * SCALE
                         or hi + excess * SCALE < RELEASE_MIN * SCALE)):
                failures.append(visit.index)
            if visit.arm >= SAME and visit.edge:
                e = edges[visit.bank, visit.arm, visit.residue]
                if hi <= 35 * SCALE:
                    e["onset delayed" if excess > 0 else "onset free"].append((lo, hi))
                if lo >= 35 * SCALE:
                    e["release delayed" if excess > 0 else "release free"].append((lo, hi))
        if show_rows:
            bit = "." if visit.arm >= SHAM else str(int(bool(visit.value & BANK)))
            print(f"{visit.index:4d} {NAMES[visit.arm]:9s} {visit.bank} {visit.phase} {bit} "
                  f"{visit.offset:+4d} {lo / SCALE:+7.2f}..{hi / SCALE:+7.2f} "
                  f"{clocks:3d} {category}")

    for bank in range(2):
        print(f"Withheld {'rise' if bank else 'fall'} {dict(heldout[bank])}")
    for (name, phase, side), counter in sorted(quiet.items()):
        print(f"Quiet {name} residue {phase} {side} {dict(sorted(counter.items()))}")
    for (bank, arm, phase), e in sorted(edges.items()):
        if not all(e[k] for k in ("onset free", "onset delayed", "release free", "release delayed")):
            continue
        onset = max(lo for lo, _ in e["onset free"]), min(hi for _, hi in e["onset delayed"])
        release = max(lo for lo, _ in e["release delayed"]), min(hi for _, hi in e["release free"])
        print(f"Observed {NAMES[arm]} {'rise' if bank else 'fall'} residue {phase} "
              f"onset {onset[0] / SCALE:+.2f}..{onset[1] / SCALE:+.2f} "
              f"release {release[0] / SCALE:+.2f}..{release[1] / SCALE:+.2f}")
    covered = (all(heldout[b]["old"] and heldout[b]["new"] for b in range(2))
               and all({"before", "held", "after"} <= marked[b, arm]
                       for b in range(2) for arm in range(SHAM, REMOTE + 1)))
    if header[1] >= 2:
        print("Visits without a witnessed BANK transition:", sum(not visit.edge for visit in visits))
    if failures:
        print("Contradictory rows", *failures)
    if not covered:
        print("The required holdout or stable RAM windows lack a witness")
    return covered and not failures and not header[6]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="raw RSA1 packet or cold mailbox")
    parser.add_argument("--rows", action="store_true", help="show all visits and straddlers")
    parser.add_argument("--check", action="store_true", help="require a passing packet")
    args = parser.parse_args()
    try:
        header, anchors, visits, warmups = read(args.capture, include_warmups=True)
        passed = summarize(header, anchors, visits, args.rows, warmups)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
