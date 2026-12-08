"""Version 4 PI packet with CPU delivery held and PI alone on IP2."""

from itertools import product
import struct

from check_rdp_vi_fetch import subtract, union
from pi_serial_phase import CAUSE_OBSERVERS, LINES, VIDEO, SENTINEL, phase_packet
from pi_serial_audio import EXTRA, audio_issues, decode_audio_row, event, indexed, overlap, paired_pcm

DELAYS = (36542, 36582, 36676)
OPEN = 34800
IP2, MI_PI = 0x400, 0x10
CASES = tuple(product(range(2), LINES, VIDEO, (False, True), (False, True), DELAYS, CAUSE_OBSERVERS))
ROW = struct.Struct(">327I")
FIELDS = """clear_count set_count cause_clear cause_set before_lo cause_before_word read_lo value read_hi
cause_after_word after_hi delay opened mask_before status_before cause_before mi_before pi_before
closed mask_after status_after""".split()


def decode_cause(h, payload, block):
    if len(payload) != EXTRA.size + len(CASES) * ROW.size:
        raise ValueError(f"Unexpected PI Cause payload size {len(payload)}")
    dest, pcm, rate, first, second, lead, delay, audio_delay = EXTRA.unpack_from(payload)
    rows = []
    for key, words in zip(CASES, ROW.iter_unpack(payload[EXTRA.size:]), strict=True):
        row = decode_audio_row(words[:306], block, *key[:5], key[6])
        c = dict(zip(FIELDS, words[306:], strict=True))
        issue = row["block"]["issue"]
        edge = [c["clear_count"], c["set_count"]] if c["cause_set"] & IP2 else None
        tap = [c["read_lo"], c["read_hi"]]
        row.update(cause=c, requested_delay=key[5], issue_to_ip2=subtract(edge, issue) if edge else None,
                   aperture=edge, word_aperture=tap, issue_to_word=subtract(tap, issue),
                   word_minus_ip2=subtract(tap, edge) if edge else None,
                   ip2_width=edge[1] - edge[0] if edge else None,
                   word_width=tap[1] - tap[0],
                   word_overlaps_ip2=bool(edge and overlap(tap, edge)))
        rows.append(row)
    data = phase_packet(h, rows)
    data.update(prior_dest=dest, pcm=pcm, rate=rate, lengths=[first, second], lead=lead,
                first_delay=delay, audio_delay=audio_delay)
    return data


def cause_issues(data, expected_hash):
    issues = audio_issues(data, expected_hash)
    for row in data["trials"]:
        c, b = row["cause"], row["block"]
        tap = row["observer"] == "cause_word"
        if (c["delay"] != row["requested_delay"] or c["mask_before"] != MI_PI or c["mask_after"] != MI_PI
                or c["status_before"] & 0xff07 != IP2 or c["status_after"] & 0xff07 != IP2
                or c["mi_before"] & MI_PI or c["cause_before"] & IP2 or c["pi_before"] & 15 != 1
                or not c["cause_set"] & IP2 or c["cause_clear"] & IP2
                or not b["issue"][1] + OPEN <= c["opened"] <= c["clear_count"] <= c["set_count"]
                <= c["closed"] <= b["unmask_request"]
                or not c["opened"] <= b["issue"][1] + c["delay"] <= c["before_lo"] <= c["read_lo"]
                <= c["read_hi"] <= c["after_hi"] <= c["closed"]
                or (not tap and row["ip2_width"] > 16)
                or c["value"] not in ((SENTINEL, row["last_word"]) if tap else (0,))):
            issues.append(f"Cause arm {row['sequence']}: scope, delivery, window or word")
    return issues


def cause_summary(data, expected_hash, reference=None):
    keys = ("repeat", "line", "video", "queued", "prior", "requested_delay", "observer")
    trials = {tuple(r[k] for k in keys): r for r in data["trials"]}
    raw_controls = indexed(reference) if reference and reference["version"] == 3 else {}
    peers = {tuple(r[k] for k in keys): r for r in reference["trials"]} if reference and reference["version"] == 4 else {}
    contrasts = {}
    for key, r in trials.items():
        rep, line, video, queued, prior, delay, observer = key
        edge = r["issue_to_ip2"]
        if not edge:
            continue
        comparisons = {}
        if observer == "cause_word":
            comparisons["one_word_minus_sham"] = trials[(*key[:-1], "cause_sham")]
        if video == "visible":
            comparisons["visible_minus_blank"] = trials[rep, line, "blank", queued, prior, delay, observer]
        if queued:
            comparisons["queued_minus_idle"] = trials[rep, line, video, False, prior, delay, observer]
        if prior:
            comparisons["short_pair_minus_isolated"] = trials[rep, line, video, queued, False, delay, observer]
        label = "/".join(map(str, key))
        contrasts[label] = wants = {}
        for name, x in comparisons.items():
            if x["issue_to_ip2"] and (phase := overlap(r["issue_phase"], x["issue_phase"])):
                wants[name] = dict(phase=phase, pcm_age_overlap=paired_pcm(r, x),
                                   signed=subtract(edge, x["issue_to_ip2"]))
        for mode in ("sham", "delivery"):
            matching = [x for n in range(2) if (x := raw_controls.get((n, *key[1:5], mode)))
                        and event(x) and overlap(r["issue_phase"], x["issue_phase"])]
            if matching:
                wants[f"{mode}_minus_ip2"] = [
                    dict(repeat=x["repeat"], phase=overlap(r["issue_phase"], x["issue_phase"]),
                         pcm_age_overlap=paired_pcm(r, x), signed=subtract(event(x), edge)) for x in matching]
        matched = [x for n in range(2) if (x := peers.get((n, *key[1:]))) and x["issue_to_ip2"]
                   and overlap(r["issue_phase"], x["issue_phase"])]
        if matched:
            wants["signed_reference_deviation"] = subtract(edge, union([x["issue_to_ip2"] for x in matched]))
    return dict(complete=data["complete"], functional_issues=cause_issues(data, expected_hash),
                contrasts=contrasts, trials=data["trials"])
