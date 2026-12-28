#!/usr/bin/env python3
"""Decode PDA1 and PTR1 timed PIF/DMA accesses and protected store outcomes."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, signed
from scope_mailbox import decode as mailbox


HEAD = """
magic version stride expected count flags profile elapsed code first_pc second_pc live
ram_read ram_write origin ri ri_mode ri_select ri_config beam vi_control h_start v_start
h_sync leap saved_dram saved_mask saved_si restored_dram restored_mask restored_si restored_mi
""".split()
ROW = """
age first second geometry phase flags ri_before ri_after before_status before_mi end_lo end_hi
end_status end_mi end_cursor ack_status ack_mi
""".split()
ACTIONS = ("idle", "rd", "wr", "lw", "sw", "status", "mi", "cursor", "ram")
PDA_MAGIC, PTR_MAGIC = 0x50444131, 0x50545231
HEADER = Struct(f">{len(HEAD) + 33}I")
RECORD = Struct(f">{len(ROW) + 67}I")
OLD, STORE = 0xB8972DF1, 0x7D4B2A69


def half(taps):
    return signed(taps[1] - taps[0]) - 1


def cpu_stamp(taps, reference):
    return 2 * signed(taps[0] - reference[0]) + half(taps) - half(reference)


def decode(raw):
    if raw.startswith(b"ASMB"):
        meta, raw = mailbox(raw)
        if meta["id"] not in (4035, 4052):
            raise ValueError("Expected a PDA1 or PTR1 mailbox")
    head = HEADER.unpack_from(raw)
    header = dict(zip(HEAD, head[:len(HEAD)], strict=True))
    if (header["magic"] not in (PDA_MAGIC, PTR_MAGIC) or header["version"] != 2 or
            header["stride"] != RECORD.size or len(raw) != HEADER.size + RECORD.size * header["count"]):
        raise ValueError("Invalid PDA1/PTR1 packet")
    header["saved_pif"], header["restored_pif"], header["after_pc"] = head[-33:-17], head[-17:-1], head[-1]
    header["inherited_error"] = bool(header["saved_si"] & 8)
    rows = []
    for index, words in enumerate(RECORD.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW, words[:len(ROW)], strict=True))
        tail = words[len(ROW):]
        row["index"] = index
        row["ram"], row["pif"] = tail[:16], tail[16:32]
        row["ram_bad"], row["pif_bad"], row["guard_bad"] = tail[32:35]
        ref = row["reference"] = tail[35:38]
        row["guard"], row["precheck_lo"], row["precheck"], row["precheck_hi"], row["held"] = tail[38:43]
        row["first"], row["second"] = ACTIONS[row["first"]], ACTIONS[row["second"]]
        after, row["after_age"], row["after_geometry"] = tail[57:60]
        row["after_action"] = ACTIONS[after]
        captures = (tail[43:50], tail[50:57], tail[60:67]) if after else (tail[43:50], tail[50:57])
        slots = []
        for stamp in captures:
            if not any(stamp[:6]):
                slots.append(None)
                continue
            opening, closing = stamp[:3], stamp[3:6]
            issue, close = cpu_stamp(opening, ref) + 8, cpu_stamp(closing, ref)
            phase = (2 * ((opening[0] - header["origin"]) % 2 ** 32 % 3) + half(opening) + 8) % 6
            slots.append(dict(open=opening, close=closing, value=stamp[6], issue=issue,
                              dependent_close=close, duration=close - issue, rcp_phase=phase))
        row["slots"] = slots
        if row["precheck_hi"]:
            row["interlock_aperture"] = [2 * signed(row["precheck_lo"] - ref[0]) - half(ref),
                                         2 * signed(row["precheck_hi"] - ref[0]) + 1 - half(ref)]
        if slots[0] and slots[1]:
            row["second_aperture"] = [slots[1]["issue"] - slots[0]["issue"],
                                      slots[1]["dependent_close"] - slots[0]["issue"]]
        if len(slots) == 3 and slots[2]:
            anchor = slots[1] or slots[0]
            row["later_aperture"] = [slots[2]["issue"] - anchor["issue"],
                                     slots[2]["dependent_close"] - anchor["issue"]]
        rows.append(row)
    return header, rows


def bank(row):
    return (row["ri_before"] >> 16) & 1


def classify(rows):
    good = [r for r in rows if r["slots"][0] and r["slots"][1]]
    controls = defaultdict(list)
    for row in good:
        if row["first"] == "idle" and row["second"] == "lw":
            key = (row["phase"], row["geometry"], row["second_aperture"][0],
                   row["slots"][0]["rcp_phase"], row["slots"][1]["rcp_phase"])
            controls[key].append(row)
    signed_loads = []
    for row in good:
        if row["first"] in ("rd", "wr") and row["second"] == "lw":
            key = (row["phase"], row["geometry"], row["second_aperture"][0],
                   row["slots"][0]["rcp_phase"], row["slots"][1]["rcp_phase"])
            for control in controls.get(key, []):
                signed_loads.append(dict(row=row["index"], control=control["index"], same_bank=bank(row) == bank(control),
                                         dma=row["first"], phase=row["phase"], geometry=row["geometry"],
                                         rcp_phase=row["slots"][0]["rcp_phase"], cut=row["second_aperture"],
                                         extra=row["slots"][1]["duration"] - control["slots"][1]["duration"],
                                         flags=[row["flags"], control["flags"]]))

    groups = defaultdict(list)
    for row in good:
        dma, probe = row["first"], row["second"]
        if dma not in ("rd", "wr") or probe not in ("status", "mi", "ram"):
            continue
        value = row["slots"][1]["value"]
        positive = (not (value & 3) if probe == "status" else bool(value & 2) if probe == "mi" else value == OLD)
        groups[dma, probe, row["phase"], row["slots"][0]["rcp_phase"], bank(row)].append(
            (row["second_aperture"], positive, row["index"]))
    bounds = []
    for key, group in sorted(groups.items()):
        lo = max((x for x in group if not x[1]), key=lambda x: x[0][0], default=None)
        hi = min((x for x in group if x[1]), key=lambda x: x[0][1], default=None)
        if lo and hi:
            bounds.append(dict(key=key, change=[lo[0][0], hi[0][1]], witnesses=[lo[2], hi[2]],
                               ordered=lo[0][0] <= hi[0][1]))

    stores = []
    for r in rows:
        if r["first"] in ("rd", "wr") and r["second"] == "sw":
            target = 1 + r["geometry"]
            if r["held"]:
                outcome = "withheld"
            elif r["pif"][target] == STORE:
                outcome = "visible"
            else:
                # WR64B can replace a successfully written PIF word.
                outcome = "rejected" if r["first"] == "rd" else "no-retained-tag"
            stores.append(dict(row=r["index"], dma=r["first"], phase=r["phase"], geometry=r["geometry"],
                               outcome=outcome, bank=bank(r), cut=r.get("second_aperture"),
                               after=r.get("later_aperture"), after_action=r["after_action"],
                               after_word=r["slots"][2]["value"] if len(r["slots"]) == 3 and r["slots"][2] else None,
                               final_pif=r["pif"][target], final_ram=r["ram"][target]))

    contrasts = []
    for left in bounds:
        for right in bounds:
            if not left["ordered"] or not right["ordered"]:
                continue
            if left["key"][0] != right["key"][0] or left["key"][2:] != right["key"][2:]:
                continue
            if (left["key"][1], right["key"][1]) in (("mi", "status"), ("status", "ram"), ("mi", "ram")):
                contrasts.append(dict(dma=left["key"][0], phase=left["key"][2:], events=[left["key"][1], right["key"][1]],
                                      signed=difference(left["change"], right["change"])))
    return dict(load_contrasts=signed_loads, bounds=bounds, event_contrasts=contrasts, stores=stores)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    header, rows = decode(args.packet.read_bytes())
    print(json.dumps(dict(header=header, rows=rows, **classify(rows)), indent=2))
    if args.check and (not rows or header["flags"] or header["expected"] != header["count"] or
                       any(r["flags"] for r in rows) or header["saved_pif"] != header["restored_pif"] or
                       (header["saved_si"] ^ header["restored_si"]) & 8):
        parser.exit(1, "PDA1/PTR1 did not pass its in-ROM and restoration checks\n")


if __name__ == "__main__":
    main()
