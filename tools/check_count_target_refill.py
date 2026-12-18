#!/usr/bin/env python3
"""Decode CTR1 Count values around warm and displaced jump targets."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s27I")
ROWS = {1: Struct(">43I"), 2: Struct(">47I")}
HEAD = """
magic version count completed errors stride arms paths consumers halves runner jump jump_delay target middle
landing_tail alias sham live devices_busy pause_limit recovery_min vi_control vi_hstart vi_vstart initial_ri final_ri body_count
""".split()
ROW_FIELDS = """
visit path consumer half state errors target route peer refresh_before refresh_during refresh_after pause_written probe_ready
window_open window_close resume recovery cycles
""".split()
PATHS = ("jump-first", "jump-middle", "next-line", "same-line")
CONSUMERS = ("copy", "hot-store")
STATES = ("warm", "sham", "displaced")
PLANS = [(path, consumer, half, state) for path in range(len(PATHS))
         for consumer in range(len(CONSUMERS)) for half in range(2)
         for state in range(2 if path == 3 else 3)]


def decode(raw):
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        if header["id"] not in (1556, 1557) or header["parameter"] or header["status"]:
            raise ValueError("unexpected CTR1 mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("truncated CTR1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    layout = ROWS.get(p["version"])
    if not layout or (p["magic"], p["stride"], p["arms"], p["paths"], p["consumers"], p["halves"]) != (
        b"CTR1", layout.size, len(PLANS), len(PATHS), len(CONSUMERS), 2
    ):
        raise ValueError("unsupported CTR1 header")
    if (p["count"] != 2 * len(PLANS) or p["completed"] > p["count"] or
            len(raw) != HEADER.size + p["completed"] * layout.size):
        raise ValueError("CTR1 unexpected packet dimensions")
    p["magic"] = "CTR1"
    rows = p["rows"] = []
    for i, values in enumerate(layout.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, values[:19], strict=True))
        visit, ordinal = divmod(i, len(PLANS))
        if visit & 1:
            ordinal = len(PLANS) - 1 - ordinal
        if row["visit"] != visit or tuple(row[k] for k in ("path", "consumer", "half", "state")) != PLANS[ordinal]:
            raise ValueError(f"unexpected CTR1 visit at record {i}")
        row.update(store_backing=values[19], pre_tags=values[20:25], post_tags=values[25:30],
                   taglo=values[30], taghi=values[31], source=values[32], stamps=values[33:39],
                   copy=values[39], store=values[40], delayed=values[41], done=values[42],
                   path_name=PATHS[row["path"]], consumer_name=CONSUMERS[row["consumer"]],
                   state_name=STATES[row["state"]])
        if p["version"] == 2:
            row["edge_lo"], row["edge_hi"], row["anchor_valid"], _ = values[43:]
        rows.append(row)
    return p


def check(p):
    if p["errors"] or p["count"] != p["completed"]:
        failures = [(r["visit"], r["path_name"], r["consumer_name"], r["half"], r["state_name"], r["errors"])
                    for r in p["rows"] if r["errors"]]
        raise ValueError(f"CTR1 {p['completed']}/{p['count']}, flags {p['errors']:#x}, failed visits {failures}")
    for row in p["rows"]:
        if not row["done"] or row["errors"] or bool(row["refresh_during"] & 0x20000) == bool(p["pause_limit"]):
            raise ValueError("CTR1 missing timing or refresh witness")
        if p["version"] == 2 and not p["pause_limit"]:
            width = (row["edge_hi"] - row["edge_lo"]) & 0xFFFFFFFF
            age = (row["stamps"][2] - row["edge_hi"]) & 0xFFFFFFFF
            if not row["anchor_valid"] or not 0 < width < 64 or not 256 <= age < 288:
                raise ValueError("CTR1 missing or late refresh edge anchor")


def summarize(row):
    before, after = row["stamps"][2:4]
    entry = row["copy"] if row["consumer"] == 0 else row["store"]
    delayed = row["delayed"]
    return {
        "before_to_immediate": signed(entry, before),
        "before_to_delayed": signed(delayed, before),
        "immediate_to_after": signed(after, entry),
        "delayed_to_after": signed(after, delayed),
        "before_to_after": signed(after, before),
        "immediate_minus_delayed": signed(entry, delayed),
        "before_to_after_cpu_cycles": row["cycles"],
    }


def analysis(p):
    groups = {}
    for r in p["rows"]:
        if r["errors"]:
            continue
        key = f"{r['visit']}/{r['path_name']}/{r['consumer_name']}/{r['half']}"
        groups.setdefault(key, {})[r["state_name"]] = summarize(r)
    return {key: {
        "measurements": group,
        **{f"{state}_minus_sham": {k: val - group["sham"][k] for k, val in group[state].items()}
           for state in ("warm", "displaced") if "sham" in group and state in group},
    } for key, group in groups.items()}


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check:
        check(p)
    p["analysis"] = analysis(p)
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
