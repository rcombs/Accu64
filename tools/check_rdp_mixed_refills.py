#!/usr/bin/env python3
"""Decode MCR1 fixed CPU refill work against a mapped draw or a drained NOP list."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, shared
from scope_mailbox import decode as decode_mailbox

MAGIC = 0x4D435231
MODES = ("resident", "i_only", "clean_only", "dirty_only", "i_clean", "i_dirty")
SPACING = ("close", "spaced")
VIDEO = ("closed", "visible")
ITERATIONS = 64
FIELDS = ("magic version completed errors count stride iterations phase launch age list color depth texture scan "
          "cpu_i cpu_d i_alias d_alias sampler live load_pc call_pc short_gap long_gap scan_hash mode").split()
ROW_FIELDS = ("visit mode spacing draw visible errors command_hash bytes color_hash depth_hash pixels depth_pixels guards data_hash "
              "ri_before ri_after sp_before sp_after final_count dpc_start dpc_end dpc_current dpc_status pending ack "
              "vi_control vi_origin vi_width h_start v_start x_scale y_scale").split()
SAMPLE_FIELDS = ("start end i d i_seed d_seed dirty spacing previous beam edge_lo edge_hi offer_lo offer_hi "
                 "ack_before open close steps sum").split()
CUT_FIELDS = "gate current_lo current current_hi mi_lo mi mi_hi beam status close".split()
TAG_FIELDS = ("i_before", "d_before", "i_after", "d_after")
HEADER = Struct(f">{len(FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS) + 44 + ITERATIONS * 4}I")
ARMS = 2 * 2 * 2 * len(MODES)
SHORT_CASES = {2: (0, 1, 3, 5), 3: (0, 5), 4: (0, 5)}
SHORT_ID = 1573


def elapsed(after, before):
    return (after - before) & 0xFFFFFFFF


def decode_work(r, words, sequence):
    mode, spacing, visible = (r[key] for key in ("mode", "spacing", "visible"))
    s = words[len(ROW_FIELDS):]
    cut = len(SAMPLE_FIELDS)
    sample = dict(zip(SAMPLE_FIELDS, s[:cut], strict=True))
    sample["before"] = dict(zip(CUT_FIELDS, s[cut:cut + len(CUT_FIELDS)], strict=True))
    cut += len(CUT_FIELDS)
    sample["after"] = dict(zip(CUT_FIELDS, s[cut:cut + len(CUT_FIELDS)], strict=True))
    cut += len(CUT_FIELDS)
    sample["saved_lo"], sample["saved_hi"], sample["ack_mask"] = s[cut:cut + 3]
    if s[cut + 3]:
        sample["age"] = s[cut + 3]
    sample["tags"] = [dict(zip(TAG_FIELDS, s[j:j + 4], strict=True)) for j in range(44, len(s), 4)]
    r.update(sequence=sequence, work=MODES[mode], gap=SPACING[spacing], scanout=VIDEO[visible], sample=sample)
    if sample["offer_hi"]:
        r["offer"] = interval(sample["offer_lo"], sample["offer_hi"], sample["edge_lo"], sample["edge_hi"])
        r["opening"] = interval(sample["open"], sample["open"], sample["edge_lo"], sample["edge_hi"])
        r["from_end"] = interval(sample["open"], sample["open"], sample["offer_lo"], sample["offer_hi"])
        r["count"] = elapsed(sample["close"], sample["open"])
        r["cursor_advance"] = sample["after"]["current"] - sample["before"]["current"]
    return r


def decode(raw):
    mailbox_id = None
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        mailbox_id = mail["id"]
        if mailbox_id not in (1534, SHORT_ID) or (mail["parameter"], mail["status"], mail["raw_magic"]) != (0, 0, "MCR1"):
            raise ValueError("expected a #1534 MCR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short MCR1 header")
    packet = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    short = SHORT_CASES.get(packet["version"])
    if (packet["version"] not in (1, 2, 3, 4) or mailbox_id not in (None, SHORT_ID if short else 1534) or
            (packet["magic"], packet["count"], packet["stride"], packet["iterations"]) !=
            (MAGIC, 2 * (len(short) if short else ARMS), ROW.size, ITERATIONS)):
        raise ValueError("unsupported MCR1 packet format")
    if packet["completed"] > packet["count"] or len(raw) != HEADER.size + packet["completed"] * ROW.size:
        raise ValueError("MCR1 length disagrees with its completed count")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if short:
            draw, arm = divmod(i, len(short))
            visit, visible, spacing, mode = 0, 1, 0, short[arm]
        else:
            visit, arm = divmod(i, ARMS)
            if visit:
                arm = ARMS - 1 - arm
            selection, mode = divmod(arm, len(MODES))
            selection, spacing = divmod(selection, 2)
            visible, draw = divmod(selection, 2)
        r = dict(zip(ROW_FIELDS, words[:len(ROW_FIELDS)], strict=True))
        if (r["visit"], r["visible"], r["draw"], r["spacing"], r["mode"]) != (visit, visible, draw, spacing, mode):
            raise ValueError(f"unexpected MCR1 schedule at row {i + 1}")
        decode_work(r, words, i + 1)
        rows.append(r)
    packet.update(rows=rows, sha256=sha256(raw).hexdigest())
    packet["contrasts"] = list(compare(rows))
    return packet


def contrast(terms, **labels):
    rows = [row for row, _ in terms]
    return dict(labels, rows=[r["sequence"] for r in rows],
                offer=shared(*(r["offer"] for r in rows)), opening=shared(*(r["opening"] for r in rows)),
                same_opening_beam=len({r["sample"]["before"]["beam"] for r in rows}) == 1,
                equal_initial_ri=len({r["ri_before"] for r in rows}) == 1,
                count=sum(row["count"] * sign for row, sign in terms))


def compare(rows, axes=()):
    index = {(tuple(r[axis] for axis in axes), r["visit"], r["visible"], r["draw"], r["spacing"], r["work"]): r
             for r in rows if not r["errors"] and "count" in r}
    for (conditions, visit, visible, draw, spacing, mode), live in index.items():
        if not draw:
            continue
        def paired(requested, live_draw):
            return index.get((conditions, visit, visible, live_draw, spacing, requested))
        idle = paired(mode, 0)
        if idle is None:
            continue
        label = dict(zip(axes, conditions, strict=True), visit=visit, scanout=VIDEO[visible],
                     gap=SPACING[spacing], work=mode)
        yield contrast(((live, 1), (idle, -1)), kind="live_minus_nop", **label)
        resident = [(paired("resident", 1), -1), (paired("resident", 0), 1)]
        if mode != "resident" and all(r for r, _ in resident):
            yield contrast(((live, 1), (idle, -1), *resident), kind="hit_adjusted_raster_penalty", **label)
        if mode in ("i_clean", "i_dirty"):
            data = "clean_only" if mode == "i_clean" else "dirty_only"
            live_terms = ((live, 1), (paired("i_only", 1), -1), (paired(data, 1), -1), (paired("resident", 1), 1))
            idle_terms = ((idle, 1), (paired("i_only", 0), -1), (paired(data, 0), -1), (paired("resident", 0), 1))
            if all(r for r, _ in (*live_terms, *idle_terms)):
                yield contrast(live_terms, kind="mixed_interaction_live", **label)
                yield contrast(idle_terms, kind="mixed_interaction_nop", **label)
                yield contrast((*live_terms, *((r, -sign) for r, sign in idle_terms)),
                               kind="mixed_interaction_raster", **label)


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        bad = [(r["sequence"], r["work"], f"{r['errors']:#x}") for r in packet["rows"] if r["errors"]]
        raise ValueError(f"MCR1 guest result {packet['completed']}/{packet['count']}, "
                         f"flags {packet['errors']:#x}, rows {bad[:16]}")
    fields = ("phase", "launch", "age", "list", "color", "depth", "texture", "scan", "cpu_i", "cpu_d",
              "i_alias", "d_alias", "short_gap", "long_gap", "mode")
    age = 48640 if packet["version"] == 4 else 49152
    if tuple(packet[k] for k in fields) != (192, 576, age, 0x500000, 0x508000, 0x3C8000, 0x555000, 0x560000,
                                          0x420000, 0x422800, 0x4000, 0x2000, 4, 18, 0x005041FC):
        raise ValueError("MCR1 placement, phase or render mode differs")
    outputs, backing = {}, {}
    for r in packet["rows"]:
        s = r["sample"]
        pixels = (12 if packet["version"] in (3, 4) else 96 * 224) if r["draw"] else 0
        hashes = r["command_hash"], r["color_hash"], r["depth_hash"]
        if ((packet["version"] == 4 and s.get("age") != age) or
            s["steps"] != ITERATIONS or r["bytes"] != 2696 or not 0 < r["count"] < 8192 or
            r["pixels"] != pixels or r["depth_pixels"] != pixels or r["guards"] or
            r["data_hash"] != backing.setdefault(s["dirty"], r["data_hash"]) or
            hashes != outputs.setdefault(r["draw"], hashes) or
            (s["before"]["mi"] | s["after"]["mi"] | r["ack"]) & 0x20 or
            bool(r["pending"] & 0x20) != bool(r["draw"]) or
            (r["dpc_start"], r["dpc_end"], r["dpc_current"]) != (packet["list"], s["end"], s["end"])):
            raise ValueError(f"MCR1 witness mismatch at row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
