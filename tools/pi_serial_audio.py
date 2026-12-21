"""Version 3 PI serial packet with short history and queued silent PCM."""

from itertools import product
import struct

from check_rdp_vi_fetch import subtract, union
from pi_serial_phase import LINES, VIDEO, OBSERVERS, decode_phase_row, phase_packet, phase_issues

CASES = tuple(product(range(2), LINES, VIDEO, (False, True), (False, True), OBSERVERS))
EXTRA = struct.Struct(">8I")
ROW = struct.Struct(">306I")
OFFSET = 192
FIFO_FIELDS = "control status_before len status_after beam mi".split()


def decode_audio(h, payload, block):
    if len(payload) != EXTRA.size + len(CASES) * ROW.size:
        raise ValueError(f"Unexpected PI audio payload size {len(payload)}")
    dest, pcm, rate, first, second, lead, delay, audio_delay = EXTRA.unpack_from(payload)
    rows = [decode_audio_row(w, block, *key)
            for key, w in zip(CASES, ROW.iter_unpack(payload[EXTRA.size:]), strict=True)]
    data = phase_packet(h, rows)
    data.update(prior_dest=dest, pcm=pcm, rate=rate, lengths=[first, second], lead=lead,
                first_delay=delay, audio_delay=audio_delay)
    return data


def decode_audio_row(w, block, rep, line, video, queued, prior, observer):
    row = decode_phase_row(w[:273], block, rep, line, OFFSET, video, prior, observer)
    row.update(sequence=w[273], queued=queued, guest_queued=w[274], prior_last=w[275],
               first_edge=list(w[276:278]), pcm_offers=[list(w[278:280]), list(w[280:282])],
               fifo=[dict(time=list(w[i:i + 2]), **dict(zip(FIFO_FIELDS, w[i + 2:i + 8], strict=True)))
                     for i in (282, 290, 298)])
    b = row["block"]
    row["offer_gap"] = subtract(b["issue"], row["previous"]["issue"]) if prior else None
    row["pcm_to_issue"] = subtract(b["issue"], row["pcm_offers"][1]) if queued else None
    return row

def audio_issues(data, expected_hash):
    issues = phase_issues(data, expected_hash, short_pair=True)
    dest, pcm = data["prior_dest"], data["pcm"]
    if (not dest or dest & 511 or dest == data["dest"] or not pcm or pcm & 0x1fff or
            (data["rate"], data["lengths"], data["lead"], data["audio_delay"])
            != (0x5f0, [1024, 1088], 26, 256) or data["first_delay"] not in (864, 1024)):
        issues.append("PI audio buffer, DAC or anchor configuration")
    for idx, r in enumerate(data["trials"]):
        tag = "/".join(str(r[k]) for k in ("repeat", "line", "video", "queued", "prior", "observer"))
        first, second, done = r["fifo"]
        a, b = r["previous"], r["block"]
        sequence = idx + 1 if r["repeat"] == 0 else 3 * len(data["trials"]) // 2 - idx
        early_line = r["line"] - data["lead"]
        flags = 0xc0000000 if r["queued"] else 0
        if ((r["sequence"], r["guest_queued"]) != (sequence, r["queued"]) or
                r["first_edge"][0] >= r["first_edge"][1] or
                first["beam"] & 0x3fe != early_line or second["beam"] & 0x3fe != r["line"] or
                not (r["first_edge"][1] <= first["time"][0] <= first["time"][1] < second["time"][0]
                     <= second["time"][1] < b["issue"][0] < b["receive"] <= done["time"][0]
                     <= done["time"][1])):
            issues.append(f"{tag}: reciprocal sequence or AI sample aperture")
        if any(s["status_before"] & 0xc0000000 != flags or s["status_after"] & 0xc0000000 != flags
               for s in r["fifo"]):
            issues.append(f"{tag}: confirmed AI FIFO state")
        if r["queued"]:
            x, y = r["pcm_offers"]
            if (not r["first_edge"][1] + data["audio_delay"] <= x[0] < x[1] <= y[0] < y[1] <= first["time"][0]
                    or not 0 < done["len"] < second["len"] < first["len"] <= data["lengths"][0]
                    or any(s["len"] & 7 for s in r["fifo"])):
                issues.append(f"{tag}: PCM admission or service")
        elif any(s["len"] for s in r["fifo"]) or any(any(x) for x in r["pcm_offers"]):
            issues.append(f"{tag}: idle AI control")
        if a:
            cart = b["cart"] + 4096
            index = (cart + 4092 - data["source"]) // 2
            words = [(i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff for i in (index, index + 1)]
            if (a["failed"] or a["bytes"] != 4096 or a["cart"] != cart or a["beam"] & 0x3fe != early_line or
                    a["terminal_dram"] != dest + 4096 or a["terminal_cart"] != cart + 4096 or
                    (a["busy_status"] & 15, a["raw_status"] & 15) != (1, 8) or
                    not a["raw_mi"] & 16 or not a["raw_cause"] & 0x400 or
                    a["finish_status"] & 15 or a["finish_mi"] & 16 or a["finish_cause"] & 0x400 or
                    not first["time"][1] < a["issue"][0] <= a["issue"][1] or
                    not a["raw"] or not a["issue"][1] <= a["raw"][0] <= a["raw"][1] < b["issue"][0] or
                    not 38000 <= b["issue"][0] - a["issue"][0] <= 38500 or
                    a["target"] != r["first_edge"][1] + data["first_delay"] or
                    a["mismatches"] or a["guard_errors"] or
                    a["data_hash"] != expected_hash(cart - data["source"], 4096) or
                    r["prior_last"] != words[0] << 16 | words[1]):
                issues.append(f"{tag}: short prior PI transfer, ACK, data or actual gap")
        elif r["prior_last"]:
            issues.append(f"{tag}: isolated offer has prior readback")
    return issues


def overlap(a, b):
    lo = max(a[0], b[0])
    hi = min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def paired_pcm(a, b):
    return overlap(a["pcm_to_issue"], b["pcm_to_issue"]) if a["queued"] and b["queued"] else None


def event(r):
    return r["issue_to_pre_ack"] if r["observer"] == "delivery" else r["block"]["issue_to_raw"]


def indexed(data):
    return {tuple(r[k] for k in ("repeat", "line", "video", "queued", "prior", "observer")): r
            for r in data["trials"]}


def audio_summary(data, expected_hash, reference=None):
    trials = indexed(data)
    controls = {}
    deviations = {}
    for key, r in trials.items():
        rep, line, video, queued, prior, observer = key
        candidates = {}
        if queued:
            candidates["queued_minus_idle"] = trials[rep, line, video, False, prior, observer]
        if prior:
            candidates["short_pair_minus_isolated"] = trials[rep, line, video, queued, False, observer]
        if video == "visible":
            candidates["visible_minus_blank"] = trials[rep, line, "blank", queued, prior, observer]
        if observer != "sham":
            name = "tap_minus_raw_sham" if observer == "tap" else "pre_ack_minus_raw_sham"
            candidates[name] = trials[rep, line, video, queued, prior, "sham"]
        label = "/".join(map(str, key))
        controls[label] = {
            name: dict(overlap=phase, pcm_age_overlap=paired_pcm(r, x),
                       issue_ai_len=[r["fifo"][1]["len"], x["fifo"][1]["len"]],
                       signed=subtract(event(r), event(x)))
            for name, x in candidates.items() if event(r) and event(x)
            and (phase := overlap(r["issue_phase"], x["issue_phase"]))
        }
    if reference:
        other = indexed(reference)
        for key, r in trials.items():
            candidates = (other[n, *key[1:]] for n in range(2))
            matching = [row for row in candidates if event(row) and overlap(r["issue_phase"], row["issue_phase"])]
            matched_pcm = [row for row in matching if paired_pcm(r, row)]
            deviations["/".join(map(str, key))] = dict(
                matched=len(matching), matched_pcm=len(matched_pcm),
                signed=subtract(event(r), union([event(row) for row in matching])) if event(r) and matching else None,
                signed_matched_pcm=subtract(event(r), union([event(row) for row in matched_pcm]))
                if event(r) and matched_pcm else None)

    return dict(complete=data["complete"], functional_issues=audio_issues(data, expected_hash),
                contrasts=controls, signed_reference_deviation=deviations, trials=data["trials"])
