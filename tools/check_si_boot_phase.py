#!/usr/bin/env python3
"""Decode #559's idle PIF reply phases and Count intervals at boot."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import PERIOD, TEST_ID, clocks, delta, half
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">34I")
ROW = Struct(">14I")
ENTRY = Struct(">14I")
EPOCH = Struct(">13I")
POSITIONS = 6
READS = 1 + 2 * POSITIONS
RECOVERED = 8192
SCOPE = 0x28
ENTRY_CONTROL, ENTRY_READ = 0x29, 0x2A
EPOCH_CLOCK, EPOCH_CONTROL = 0x2B, 0x2C
EPOCH_RESET, EPOCH_UNBROKEN = 0x2D, 0x2E
EPOCH_PAIR = (EPOCH_RESET, EPOCH_UNBROKEN)
EPOCH_SCOPES = (EPOCH_CLOCK, EPOCH_CONTROL, *EPOCH_PAIR)
ENTRY_SCOPES = (ENTRY_CONTROL, ENTRY_READ, *EPOCH_SCOPES)
MIN_READ_CLOCKS = 1957
CLOCKS = 2 * PERIOD
CLOSE_SKEW = 3


def phase_bracket(rows):
    """Return the serial phases consistent with all measured closes."""
    if not rows or any("clocks" not in row for row in rows):
        return []
    first = rows[0]["close_residue"]
    phases = [(first - delay) % CLOCKS for delay in range(CLOSE_SKEW + 1)]
    for row in rows:
        phases = [phase for phase in phases if fits_phase(row, phase)]
    return phases


def earliest(row, phase):
    return MIN_READ_CLOCKS + (phase - row["open_residue"] - MIN_READ_CLOCKS) % CLOCKS


def fits_phase(row, phase):
    excess = row["clocks"] - earliest(row, phase)
    return excess >= 0 and excess % CLOCKS <= CLOSE_SKEW


def trace(words):
    before_si, before_mi = words[:2]
    issue, close = words[2:5], words[5:8]
    value, after_si, after_mi, done = words[8:]
    row = dict(before_si=before_si, before_mi=before_mi, issue=issue, close=close,
               value=value, after_si=after_si, after_mi=after_mi, done=done)
    if done and all(half(t) in (0, 1) and delta(t[2], t[0]) == 3 for t in (issue, close)):
        row.update(open_half=half(issue), close_half=half(close),
                   open_count_mod48=issue[2] % PERIOD, close_count_mod48=close[0] % PERIOD,
                   open_residue=(2 * issue[2] + half(issue)) % CLOCKS,
                   close_residue=(2 * close[0] + half(close)) % CLOCKS,
                   clocks=clocks(issue, 2, close, 0))
    return row


def link_count_ledger(row, ipl3):
    if "clocks" not in row or ipl3["magic"] != 0x41434331:
        return
    # The Stage 1 single taps do not identify their halves. The raw
    # projection deliberately omits the interval up to the reset itself.
    old_clocks = 2 * delta(ipl3["before_reset"], ipl3["first"])
    close_clocks = 2 * row["close"][0] + row["close_half"]
    raw = old_clocks + close_clocks
    since_after = close_clocks - 2 * ipl3["after_reset"]
    row.update(raw_first_to_close_clocks=raw, raw_first_to_close_residue=raw % CLOCKS,
               after_reset_tap_to_close_clocks=[since_after - 1, since_after])


def signed_residue(clocks):
    return (clocks + PERIOD) % CLOCKS - PERIOD


def link_epoch_pair(row, ipl3, parameter):
    if "clocks" not in row or ipl3["magic"] != 0x41434331:
        return
    close = row["close"][0]
    row["absolute_close_signed_residue"] = signed_residue(2 * close + row["close_half"])
    if parameter == EPOCH_UNBROKEN:
        since_first = 2 * delta(close, ipl3["first"]) + row["close_half"]
        # The single early Count read leaves its half unresolved.
        elapsed = [since_first - 1, since_first]
        row["continuous_first_to_close_clocks"] = elapsed
        row["continuous_first_to_close_signed_residues"] = [signed_residue(n) for n in elapsed]
    else:
        link_count_ledger(row, ipl3)
        row["raw_first_to_close_signed_residue"] = signed_residue(row["raw_first_to_close_clocks"])


def epoch_bridge(old, new, stamp):
    """Intersect the four cross-reset brackets in CPU clocks."""
    bounds = []
    for left in (1, 3):
        for right in (1, 3):
            ticks = (new[right] - old[left]) & 0xFFFFFF
            if not 0 < ticks <= 1024:
                return None
            # Either Count tap has an unknown half. The DPC tick is
            # 3/2 CPU clocks, with one tick of endpoint quantization.
            lead_low = 2 * (stamp - old[left + 1]) - 1
            lead_high = 2 * (stamp - old[left - 1]) + 1
            tail_low, tail_high = 2 * new[right - 1], 2 * new[right + 1] + 1
            bounds.append((3 * ticks // 2 - 2 - lead_high - tail_high,
                           (3 * ticks + 1) // 2 + 2 - lead_low - tail_low))
    lower, upper = max(x[0] for x in bounds), min(x[1] for x in bounds)
    return [lower, upper] if lower <= upper else None


def link_epoch(p, words):
    magic, profile, code, *samples = words
    old, new = samples[:5], samples[5:]
    p["epoch"] = dict(magic=magic, profile=profile, code=code, old=old, new=new)
    if (magic != 0x42454331 or profile != EPOCH_CLOCK or
            not all(0 < ((taps[3] - taps[1]) & 0xFFFFFF) <= 1024 for taps in (old, new))):
        return
    ipl3 = p["ipl3"]
    p["epoch"]["stored_old_to_zero_clocks"] = epoch_bridge(old, new, ipl3["before_reset"])
    # Bridge from the first stamp directly so the unknown half of the
    # stored old stamp does not widen the first-to-close interval.
    first = epoch_bridge(old, new, ipl3["first"])
    if first is None:
        return
    for row in (p["entry"], *p["rows"][:1]):
        if "close_half" in row:
            close = 2 * row["close"][0] + row["close_half"]
            row["continuous_first_to_close_clocks"] = [first[0] + close, first[1] + close]


def decode(raw, *, continuous_count=False):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if ((mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST_ID, "SBP1")
                or mailbox["parameter"] not in (SCOPE, *ENTRY_SCOPES)):
            raise ValueError("Expected a #559 SBP1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SBP1 header")
    words = HEADER.unpack_from(raw)
    fields = ("magic version flags complete expected stride code load region reset elf_stamp elf_count elf_si elf_mi "
              "count_begin count_end status_before status_after cause_before cause_after mask_before mask_after "
              "busy_before busy_after ri_before ri_after vi_before vi_after").split()
    p = dict(zip(fields, words[:28], strict=True))
    end = HEADER.size + p["complete"] * ROW.size
    entry_offset = HEADER.size + READS * ROW.size
    expected_size = entry_offset + ENTRY.size if p["version"] >= 3 else end
    if p["version"] == 4:
        expected_size += EPOCH.size
    if ((p["magic"], p["stride"]) != (0x53425031, ROW.size)
            or p["version"] not in (1, 2, 3, 4) or p["complete"] > READS or len(raw) != expected_size):
        raise ValueError("Invalid SBP1 layout or size")
    parameter = SCOPE
    if p["version"] >= 3:
        parameter, flags, *entry_words = ENTRY.unpack_from(raw, entry_offset)
        expected = EPOCH_SCOPES if p["version"] == 4 else (ENTRY_CONTROL, ENTRY_READ)
        if parameter not in expected:
            raise ValueError("Invalid SBP1 ELF-entry selection")
    pair = parameter in EPOCH_PAIR
    if p["expected"] != (1 if pair else READS) or p["complete"] > p["expected"]:
        raise ValueError("Invalid SBP1 row count")
    p["ipl3"] = dict(zip(("magic", "first", "before_reset", "after_reset", "stage2_offer", "stage2_entry"),
                         words[28:], strict=True))
    if p["ipl3"]["magic"] == 0x41434331:
        old = 2 * delta(p["ipl3"]["before_reset"], p["ipl3"]["first"])
        p["first_to_before_reset_clocks"] = [old - 1, old + 1]
    p["mailbox"] = mailbox
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:end])):
        gate, flags = w[:2]
        if i:
            position = i - 1 if i <= POSITIONS else READS - 1 - i
            ready = rows[-1]["close"][0] + RECOVERED
            base = ((ready + PERIOD - 1) // PERIOD) * PERIOD
            if p["version"] == 1:
                expected_gate = base + (PERIOD // POSITIONS) * position
            else:
                anchor = rows[0]["close_residue"]
                opening = (anchor - MIN_READ_CLOCKS - CLOSE_SKEW - 1 + position) % CLOCKS
                expected_gate = 2 * base + opening
        else:
            expected_gate = 0
        if gate != expected_gate:
            raise ValueError(f"Unexpected SBP1 gate at row {i}")
        r = trace(w[2:])
        r.update(visit=i, gate=gate, flags=flags)
        if "clocks" in r:
            if p["version"] >= 2 and i:
                r["gate_matches"] = 2 * r["issue"][2] + r["open_half"] == gate
                if not r["gate_matches"] and not flags and not p["flags"]:
                    raise ValueError(f"SBP1 opening missed the exact gate at row {i}")
        elif not flags and not p["flags"]:
            raise ValueError(f"Malformed SBP1 stamps at row {i}")
        rows.append(r)
    phases = [] if pair else phase_bracket(rows)
    p["phase_candidates"] = phases
    if phases:
        for row in rows:
            row["earliest_clocks"] = min(earliest(row, phase) for phase in phases)
            row["clocks_after_earliest"] = row["clocks"] - row["earliest_clocks"]
    p["rows"] = rows
    if rows and not pair and not continuous_count:
        link_count_ledger(rows[0], p["ipl3"])
    if p["version"] >= 3:
        entry = p["entry"] = trace(entry_words)
        entry.update(read=parameter != ENTRY_CONTROL, flags=flags)
        if "clocks" in entry:
            from_elf = 2 * delta(entry["issue"][2], p["elf_count"]) + entry["open_half"]
            entry["elf_entry_to_open_clocks"] = [from_elf - 1, from_elf]
            if entry["read"] and not pair:
                link_count_ledger(entry, p["ipl3"])
        if "clocks" in entry and rows and "clocks" in rows[0]:
            late = rows[0]
            entry.update(open_to_late_open_clocks=clocks(entry["issue"], 2, late["issue"], 2),
                         close_to_late_open_clocks=clocks(entry["close"], 0, late["issue"], 2),
                         close_to_late_close_clocks=clocks(entry["close"], 0, late["close"], 0))
            if pair:
                entry["close_to_late_close_signed_residue"] = signed_residue(entry["close_to_late_close_clocks"])
            elif entry["read"]:
                entry["shared_phase_candidates"] = [phase for phase in phases if fits_phase(entry, phase)]
        if pair:
            for row in (entry, *rows):
                link_epoch_pair(row, p["ipl3"], parameter)
    if mailbox and mailbox["parameter"] != parameter:
        raise ValueError("SBP1 packet differs from the selected parameter")
    if p["version"] == 4:
        link_epoch(p, EPOCH.unpack_from(raw, entry_offset + ENTRY.size))
    return p


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing capture")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(p, indent=2))
    valid_timing = (all(row.get("clocks", 0) >= MIN_READ_CLOCKS for row in p["rows"])
                    if p["expected"] == 1 else p["phase_candidates"])
    return bool(args.check and (p["flags"] or p["complete"] != p["expected"] or not valid_timing
                                or (p["version"] >= 3 and "clocks" not in p["entry"])
                                or any(row["flags"] for row in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
