#!/usr/bin/env python3
"""Read SLO1 payload and independent CPU/SP timing brackets."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">22I")
ROWS = {1: Struct(">38I"), 2: Struct(">41I")}
FIELDS = ("magic", "version", "stride", "profile", "count", "complete", "flags", "elapsed",
          "cpu", "issue_pc", "drain_pc", "rsp_pc", "offer_pc", "pre_pc", "post_pc",
          "ram", "tag", "other", "local", "vi_control", "vi_h", "vi_v")
ROW_FIELDS = ("pad", "variant", "observer", "bank", "flags",
              "edge_lo", "edge_hi", "ri_before", "ri_edge", "prime", "prime_value",
              "release_lo", "release_hi", "issue_lo", "issue_hi", "drain_lo", "drain_hi",
              "early_lo", "early_cause", "early_hi", "irq_lo", "irq_hi", "cause", "ready",
              "tag", "companion", "guard_below", "guard_above", "backing", "backing_errors",
              "sp_status", "sp_pc", "sp_mem", "sp_dram", "sp_len", "pending", "ack", "ri_after")
ORDERED_FIELDS = ("ordered_lo", "ordered_hi", "ordered_value")
VARIANTS = ("one", "four", "same-row", "SP-sham", "CPU-sham")
OBSERVERS = ("payload", "pre", "post", "drain", "retired")
OLD, NEW = 0xa9106432, 0x925ba617


def shift(stamp, base):
    return ((stamp - base + (1 << 31)) % (1 << 32)) - (1 << 31)


def aperture(row, name):
    return (shift(row[name + "_lo"], row["release_hi"]),
            shift(row[name + "_hi"], row["release_lo"]))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"], mailbox["status"]) != (2488, "SLO1", 0):
            raise ValueError("Expected a SLO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SLO1 header")
    p = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    layout = ROWS.get(p["version"])
    if (p["magic"] != 0x534c4f31 or layout is None or p["stride"] != layout.size or
            p["complete"] > p["count"] or len(raw) != HEADER.size + p["complete"] * layout.size):
        raise ValueError("Invalid SLO1 packet")
    fields = ROW_FIELDS
    if p["version"] == 2:
        fields = ROW_FIELDS[:24] + ORDERED_FIELDS + ROW_FIELDS[24:]
    p["rows"] = [dict(zip(fields, row, strict=True)) for row in layout.iter_unpack(raw[HEADER.size:])]
    p["mailbox"] = mailbox
    return p


def summarize(p):
    index = {(row["bank"], row["pad"], row["variant"], row["observer"]): row for row in p["rows"]}
    for key, row in index.items():
        bank, pad, variant, observer = key
        if row["flags"]:
            yield f"  failed bank={bank} pad={pad} {VARIANTS[variant]} {OBSERVERS[observer]} flags={row['flags']:#x}"
        if observer:
            continue
        payload = {OLD: "old", NEW: "new"}.get(row["tag"], f"{row['tag']:08x}")
        taps = ""
        for obs, field in ((1, "irq"), (2, "irq"), (3, "drain"), (4, "irq")):
            marker = index.get((bank, pad, variant, obs))
            if marker and not marker["flags"]:
                taps += f" {OBSERVERS[obs]}={aperture(marker, field)}"
                if obs == 3 and "ordered_lo" in marker:
                    taps += f" ordered={aperture(marker, 'ordered')}"
        yield f"  bank={bank} pad={pad:3} {VARIANTS[variant]:8} {payload:8} issue={aperture(row, 'issue')}{taps}"


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true", help="retain the raw Count stamps and device witnesses")
    args = parser.parse_args()
    for path in args.packet:
        p = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(packet=str(path), **p)))
        else:
            print(f"{path}: {p['complete']}/{p['count']} flags={p['flags']:#x} {p['elapsed']/46875:.3f} ms")
            print("\n".join(summarize(p)))


if __name__ == "__main__":
    main()
