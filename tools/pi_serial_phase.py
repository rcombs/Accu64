"""Version 2 packet for the phase-matched serial PI follow-up."""

from itertools import product
import struct

from check_rdp_vi_fetch import VI_NAMES, subtract, union

LINES = (208, 288)
OFFSETS = (0, 2, 192)
VIDEO = ("blank", "visible")
OBSERVERS = ("sham", "tap", "delivery")
CAUSE_OBSERVERS = ("cause_sham", "cause_word")
CASES = tuple(product(range(2), LINES, OFFSETS, VIDEO, (False, True), OBSERVERS))
ROW = struct.Struct(">273I")
TAP_COUNT = 32
SENTINEL = 0x2d7e2d7e
DEVICE_FIELDS = "current h_start ai_len ai_status pi_dram pi_cart pi_status mi cause".split()
PAIR_FIELDS = "failed guest_visible guest_prior guest_observer guest_line guest_offset setup_beam".split()
MARK_FIELDS = "beam_before beam_after irq_entry irq_cause irq_mi irq_status tap_count".split()


def decode_phase_row(words, block, repeat, line, offset, video, prior, observer):
    row = dict(repeat=repeat, line=line, offset=offset, video=video, prior=prior, observer=observer)
    row.update(zip(PAIR_FIELDS, words[:7], strict=True))
    row.update(edge=list(words[7:9]), beam_issue=list(words[9:11]))
    row.update(zip(MARK_FIELDS, words[11:18], strict=True))
    row.update(domain=list(words[18:22]), sp=words[22], dp=words[23], si=words[24], last_word=words[25])
    for i, name in enumerate(("before", "raw_state", "after")):
        start = 26 + i * len(DEVICE_FIELDS)
        row[name] = dict(zip(DEVICE_FIELDS, words[start:start + len(DEVICE_FIELDS)], strict=True))
    row["previous"] = block(words[53:83]) if prior else None
    b = row["block"] = block(words[83:113])
    row["issue_phase"] = subtract(b["issue"], row["edge"])
    row["issue_to_pre_ack"] = subtract([row["irq_entry"]] * 2, b["issue"]) if row["irq_mi"] else None
    row["pre_ack_to_callback"] = b["callback"] - row["irq_entry"] if row["irq_mi"] else None
    row["callback_to_return"] = b["receive"] - b["callback"] if b["receive"] else None
    count = row["tap_count"]
    row["taps"] = [dict(time=list(words[i:i + 2]), value=words[i + 2], mi_before=words[i + 3],
                        mi_after=words[i + 4])
                   for i in range(113, 113 + min(count, TAP_COUNT) * 5, 5)]
    last_old = next((tap["time"] for tap in reversed(row["taps"]) if tap["value"] == SENTINEL), None)
    first_new = next((tap for tap in row["taps"] if tap["value"] == row["last_word"]), None)
    row["first_published"] = first_time = first_new["time"] if first_new else None
    row["last_sentinel"] = last_old
    row["published_before_raw"] = bool(first_new and not first_new["mi_after"] & 16)
    publication = [last_old[0], first_time[1]] if last_old and first_time else None
    row["issue_to_last_word"] = subtract(publication, b["issue"]) if publication else None
    row["last_word_to_raw"] = subtract(b["raw"], publication) if b["raw"] and publication else None
    return row


def phase_packet(h, rows):
    return dict(version=h[1], failed=h[3], tv=h[4], complete=h[5], unexpected=h[6], source=h[7],
                source_base=h[8], dest=h[9], scanout=h[10],
                vi=dict(zip(VI_NAMES, h[14:], strict=True)), trials=rows)



def decode_phase(h, payload, block):
    if len(payload) != len(CASES) * ROW.size:
        raise ValueError(f"Expected {len(CASES) * ROW.size} phase row bytes, got {len(payload)}")
    rows = [decode_phase_row(w, block, *key) for key, w in zip(CASES, ROW.iter_unpack(payload), strict=True)]
    return phase_packet(h, rows)


def fifo_matches(s, active):
    flags = s["ai_status"] & 0xc0000000
    if active:
        return flags == 0xc0000000 and s["ai_len"] > 0 and s["ai_len"] & 7 == 0
    return flags == 0 and s["ai_len"] == 0


def phase_issues(data, expected_hash, *, short_pair=False):
    issues = []
    count = len(data["trials"]) if short_pair else len(CASES)
    if (data["failed"], data["tv"], data["complete"], data["unexpected"]) != (0, 1, count, 0):
        issues.append(f"Guest flags {data['failed']:#x}, {data['complete']}/{count} complete, "
                      f"unexpected IRQs {data['unexpected']}")
    base, dest, source = (data[name] for name in ("source_base", "dest", "source"))
    if (not 0x10000000 <= source <= base < source + 512 or base & 511 or source & 1
            or not dest or dest & 511):
        issues.append("ROM and RDRAM alignment")
    vi = data["vi"]
    if (vi["control"], vi["origin"], vi["width"], vi["h_start"], vi["v_start"],
            vi["v_sync"], vi["h_sync"], vi["leap"]) != (
            0x13016, data["scanout"], 320, 0, 0x002501ff, 525, 3093, 0x0c150c15):
        issues.append("NTSC scanout setup")
    for r in data["trials"]:
        tag = "/".join(str(r[k]) for k in ("repeat", "line", "offset", "video", "prior", "observer"))
        b, previous = r["block"], r["previous"]
        cart = base + r["offset"]
        active_ai = r.get("queued", False)
        phase = r["issue_phase"]
        before, after, raw = r["before"], r["after"], r["raw_state"]
        h_start = 0x006c02ec if r["video"] == "visible" else 0
        if (r["failed"] or b["failed"] or r["domain"] != [0x40, 0x12, 0x07, 0x03] or
                r["sp"] & 0xd != 1 or r["dp"] & 0x742 or r["si"] & 3 or r["setup_beam"] & 0x3fe != 522 or
                (r["guest_visible"], r["guest_prior"], r["guest_observer"], r["guest_line"], r["guest_offset"]) !=
                (VIDEO.index(r["video"]), r["prior"], (OBSERVERS + CAUSE_OBSERVERS).index(r["observer"]), r["line"], r["offset"])):
            issues.append(f"{tag}: setup or guest flags {r['failed']:#x}/{b['failed']:#x}")
        if (not 512 <= phase[0] <= phase[1] <= 768 or
                (r["beam_before"] & 0x3fe, r["beam_after"] & 0x3fe) != (r["line"],) * 2 or
                not r["beam_issue"][0] <= b["issue"][0] <= b["issue"][1] <= r["beam_issue"][1] or
                b["target"] != r["edge"][1] + 512 or b["cart"] != cart or b["bytes"] != 4096 or
                before["pi_dram"] != dest or before["pi_cart"] != cart or before["pi_status"] & 15 or
                before["mi"] & 16 or b["busy_status"] & 15 != 1 or
                any(s["h_start"] != h_start or not fifo_matches(s, active_ai)
                    for s in (before, after))):
            issues.append(f"{tag}: actual issue phase or device state")
        if previous and not short_pair and (previous["failed"] or not previous["raw"] or previous["receive"] >= b["issue"][0]
                         or previous["cart"] != cart + 4096 or previous["terminal_cart"] != cart + 8192
                         or previous["terminal_dram"] != dest + 4096 or previous["guard_errors"]
                         or not 0 < r["line"] - (previous["beam"] & 0x3fe) < 82
                         or not 80000 <= b["issue"][0] - previous["issue"][0] <= 130000
                         or previous["data_hash"] != expected_hash(cart + 4096 - source, 4096)):
            issues.append(f"{tag}: priming transfer")
        if (not b["issue"][1] < r["irq_entry"] <= b["callback"] <= b["posted"] <= b["receive"] or
                r["irq_cause"] & 0x47c != 0x400 or not r["irq_mi"] & 16 or r["irq_status"] & 15 != 8 or
                b["callbacks"] != 1 or (b["callback_status"] | after["pi_status"]) & 15 or
                (b["callback_mi"] | after["mi"]) & 16 or after["cause"] & 0x400):
            issues.append(f"{tag}: pre-ACK service, callback or return")
        if r["observer"] in CAUSE_OBSERVERS:
            if (b["raw"] or r["tap_count"] or not b["issue"][1] <= b["unmask_request"] <= r["irq_entry"]
                    or raw["pi_status"] & 15 != 8 or not raw["mi"] & 16 or not raw["cause"] & 0x400
                    or raw["pi_dram"] != dest + 4096 or raw["pi_cart"] != cart + 4096
                    or raw["h_start"] != h_start or not fifo_matches(raw, active_ai)):
                issues.append(f"{tag}: Cause-only guard and deferred delivery")
        elif r["observer"] == "delivery":
            if b["raw"] or r["tap_count"] or not b["unmask_request"] < b["issue"][0]:
                issues.append(f"{tag}: delivery arm polled")
        else:
            if (not b["raw"] or not b["issue"][1] <= b["raw"][0] <= b["raw"][1] <= b["unmask_request"]
                    <= r["irq_entry"] or raw["pi_status"] & 15 != 8 or not raw["mi"] & 16 or
                    not raw["cause"] & 0x400 or raw["pi_dram"] != dest + 4096 or
                    raw["pi_cart"] != cart + 4096 or not 0 < r["tap_count"] <= TAP_COUNT or
                    raw["h_start"] != h_start or not fifo_matches(raw, active_ai)):
                issues.append(f"{tag}: raw MI.PI, cursor or gated delivery")
            allowed = (SENTINEL, r["last_word"]) if r["observer"] == "tap" else (0,)
            last = b["issue"][1]
            seen_new = False
            for sample in r["taps"]:
                if (sample["value"] not in allowed or not last <= sample["time"][0] <= sample["time"][1] or
                        sample["mi_before"] & 16 or (seen_new and sample["value"] != r["last_word"])):
                    issues.append(f"{tag}: tap order or value")
                last = sample["time"][1]
                seen_new |= sample["value"] == r["last_word"]
        index = (cart + 4092 - source) // 2
        halfwords = [(i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff for i in (index, index + 1)]
        if (r["last_word"] != (halfwords[0] << 16) | halfwords[1] or
                b["terminal_cart"] != cart + 4096 or b["terminal_dram"] != dest + 4096 or
                b["mismatches"] or b["guard_errors"] or b["data_hash"] != expected_hash(cart - source, 4096)):
            issues.append(f"{tag}: terminal cursors, payload or guards")
    return issues


def phase_summary(data, expected_hash, reference=None):
    def group_key(r):
        return tuple(r[k] for k in ("line", "offset", "video", "prior", "observer"))

    def group(data):
        return {(*group_key(r), r["repeat"]): r for r in data["trials"]}

    def label(key):
        return "/".join(map(str, key))

    def phases_overlap(a, b):
        return max(a["issue_phase"][0], b["issue_phase"][0]) <= min(a["issue_phase"][1], b["issue_phase"][1])

    def event(r):
        return r["block"]["issue_to_raw"] if r["observer"] != "delivery" else r["issue_to_pre_ack"]

    rows = group(data)
    groups, contrasts, deviations = {}, {}, {}
    for key in product(LINES, OFFSETS, VIDEO, (False, True), OBSERVERS):
        visits = [rows[(*key, n)] for n in range(2)]
        values = [event(r) for r in visits if event(r)]
        groups[label(key)] = dict(event=union(values) if values else None, visits=[
            dict(issue_phase=r["issue_phase"], event=event(r), last_word=r["issue_to_last_word"],
                 last_word_to_raw=r["last_word_to_raw"], published_before_raw=r["published_before_raw"],
                 pre_ack_to_callback=r["pre_ack_to_callback"],
                 callback_to_return=r["callback_to_return"]) for r in visits])
    for key, r in rows.items():
        line, offset, vis, prior, observer, rep = key
        checks = {}
        if vis == "visible":
            checks["visible_minus_blank"] = (line, offset, "blank", prior, observer, rep)
        if prior:
            checks["prior_minus_first"] = (line, offset, vis, False, observer, rep)
        if observer == "tap":
            checks["tap_minus_sham"] = (line, offset, vis, prior, "sham", rep)
        if observer == "delivery":
            checks["pre_ack_minus_raw_sham"] = (line, offset, vis, prior, "sham", rep)
        if offset:
            checks["offset_minus_aligned"] = (line, 0, vis, prior, observer, rep)
        contrasts[label(key)] = {name: subtract(event(r), event(rows[k]))
                                 for name, k in checks.items() if event(r) and event(rows[k])
                                 and phases_overlap(r, rows[k])}
    if reference:
        other = group(reference)
        for key, r in rows.items():
            candidates = [other[(*key[:-1], n)] for n in range(2)]
            matching = [event(a) for a in candidates if event(a) and phases_overlap(r, a)]
            deviations[label(key)] = dict(matched=len(matching),
                                          signed=subtract(event(r), union(matching)) if event(r) and matching else None)
    return dict(complete=data["complete"], functional_issues=phase_issues(data, expected_hash),
                groups=groups, reciprocal_contrasts=contrasts, signed_reference_deviation=deviations)
