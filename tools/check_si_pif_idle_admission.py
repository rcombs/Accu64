#!/usr/bin/env python3
"""Decode PUI1 and compare its returns with local PIF eligibility paths."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_si_pif_admission import CALL, EXCHANGES, HEAD, RETURN, block, signatures
from check_si_read_recovery import clocks, half
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">11I")
ROWS = {1: Struct(">154I"), 2: Struct(">158I"), 3: Struct(">158I")}
READS = 17
PROFILES = (0x1D0, 0x1D4)
PERIOD = 48


def signed(value):
    return (value + 2**31) % 2**32 - 2**31


def local_paths(position, selector):
    """Enumerate local continuations of the exchange, then the loop head."""
    for first in EXCHANGES:
        if int((first + RETURN)[position - 28:position].translate(str.maketrans("x-", "01")), 2) != selector:
            continue
        for more in range(5):
            for following in product(EXCHANGES, repeat=more):
                prefix = "xxx".join((first, *following))
                if more == 4:
                    yield prefix
                else:
                    for long, last, next_long in product(range(2), repeat=3):
                        yield (prefix + RETURN + HEAD + "x" + CALL +
                               block(long, last) + (CALL if last else "") + block(next_long, False))


def evidence(candidate, delay):
    return [(candidate + i, "-") for i in range(delay)] + [(candidate + delay, "x")]


def compatible(path, observations):
    return all(i < len(path) and path[i] in (value, ".") for i, value in observations)


def analyze(row):
    phase = row["reference"]
    start = row["read_open"]
    close = row["read_close"]
    slot = row["candidate"]
    delay = row["read_shift"]
    if delay not in range(3) or row["fault"]:
        return None
    observed = evidence(slot, delay)
    prior = close
    pos = slot + delay
    shifts = []
    for read in row["recovery"]:
        dt = clocks(prior, 0, read[:3], 0)
        advance = (dt - 31 * 96 + 5) // 96
        if advance not in range(3) or abs(dt - (31 + advance) * 96) > 5:
            raise ValueError("Recovery interval is off the PIF word grid")
        shifts.append(advance)
        observed.extend(evidence(pos + 1, advance))
        pos += 1 + advance
        prior = read[:3]
    position = row["position"]
    signature = row["history"] & 0xfffffff
    if signature not in signatures(position):
        raise ValueError("Unexpected exchange signature")
    paths = set(local_paths(position, signature))
    support = []
    for upload_stall in range(3):
        if row["upload_mask"] & (1 << upload_stall):
            wr = evidence(position + 75, upload_stall)
            matches = sum(compatible(path, wr + observed) for path in paths)
            support.append(dict(upload_stall=upload_stall, compatible_paths=matches))
    following = [signed(t - start[0]) for t in row["following_bank"]]
    ready_age = [
        min(signed(start[0] - row["upload_idle"][i]), signed(start[0] - row["upload_irq"][i]))
        for i in (1, 0)
    ]
    return dict(read_age_cpu=clocks(phase, 0, start, 0),
                opening_age_cpu=clocks(phase, 0, row["opening"], 0),
                read_latency_cpu=clocks(start, 2, close, 0),
                upload_ready_to_read_count=ready_age,
                next_bank_relative_count=following,
                clearance_count=signed(row["following_bank"][0] - close[2]),
                shifts=shifts, candidate=slot, model_support=support,
                observed_words=observed)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = mailbox_decode(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "PUI1"):
            raise ValueError("Expected a #559 PUI1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PUI1 packet")
    magic, version, profile, stride, count, flags, elapsed, ri_before, ri_after, store, read = HEADER.unpack_from(data)
    layout = ROWS.get(version)
    if (magic != 0x50554931 or layout is None or profile not in PROFILES or stride != layout.size or
            count > 8 or len(data) != HEADER.size + count * stride or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid PUI1 layout")
    rows = []
    recovery_base = 90 if version >= 2 else 86
    for visit, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        position, clear, horizontal, row_flags, fault, mask, candidate, shift, recovered = w[:9]
        cell = visit if profile == PROFILES[0] else 7 - visit
        if (position, clear) != ((44, 45, 46, 76)[cell // 2], cell & 1):
            raise ValueError("Wrong treatment order")
        trial = w[19:78]
        t = trial[11:]
        target, alternate, period_q8, began, previous, history, steps, breaks = w[78:86]
        row = dict(visit=visit, position=position, clear=bool(clear), horizontal=horizontal,
                   flags=row_flags, fault=fault, upload_mask=mask, candidate=candidate,
                   read_shift=signed(shift), recovered=recovered,
                   bank_after=w[9:13], ri_after=w[13], projected_bank=w[14:17], following_bank=w[17:19],
                   word=trial[5], neighbor=trial[6], ack=trial[7:9], settled=trial[9:11],
                   reference=t[:3], guard=t[3], before=t[4:6], upload=t[6:9],
                   upload_idle=t[9:11], upload_irq=t[11:13], upload_status=t[13:17], upload_ack=t[17:21],
                   opening=t[21:24], slot_close=t[24:27], read_open=t[27:30], read_close=t[30:33],
                   read_word=t[33], post=t[42:44], bank_before=t[44:47],
                   target=(target, alternate), period_q8=period_q8, acquisition_open=began,
                   prior_guard=previous, history=history, steps=steps, cadence_breaks=breaks,
                   recovery=[w[i:i+4] for i in range(recovery_base, recovery_base + READS * 4, 4)])
        if version >= 2:
            row.update(history_hits=w[86], last_projected_phase=w[87])
        if version >= 3:
            row["compact_double"] = bool(w[88])
        if not fault:
            try:
                row["analysis"] = analyze(row)
            except ValueError as exc:
                if not row_flags:
                    raise
                row["unresolved"] = str(exc)
        rows.append(row)
    return dict(version=version, profile=profile, count=count, flags=flags, elapsed=elapsed, ri=(ri_before, ri_after),
                store_pc=store, read_pc=read, rows=rows, mailbox=mailbox)


def matched(rows):
    for a in rows:
        for b in rows:
            if (not a["clear"] or b["clear"] or a["flags"] or b["flags"] or
                    not a.get("analysis") or not b.get("analysis")):
                continue
            if any(a[k] != b[k] for k in ("position", "history", "upload_mask")):
                continue
            if half(a["reference"]) != half(b["reference"]):
                continue
            if any(a["analysis"][k] != b["analysis"][k] for k in ("read_age_cpu", "opening_age_cpu")):
                continue
            age_a = a["analysis"]["upload_ready_to_read_count"]
            age_b = b["analysis"]["upload_ready_to_read_count"]
            age = (max(age_a[0], age_b[0]), min(age_a[1], age_b[1]))
            if age[0] > age[1]:
                continue
            yield dict(clear=a["visit"], crossing=b["visit"], position=a["position"],
                       upload_ready_to_read_count=age, clear_shift=a["read_shift"], crossing_shift=b["read_shift"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Include incomplete or failed visits")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if not args.raw and (packet["flags"] or packet["count"] != 8):
            raise ValueError("Incomplete or failed PUI1 capture (see --raw)")
        packet["matched"] = list(matched(packet["rows"]))
        print(json.dumps(packet, indent=2))
    except ValueError as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
