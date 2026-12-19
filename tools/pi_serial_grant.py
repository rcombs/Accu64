"""Decode the version 5 #1443 PI staging-length and final-word scope."""

from itertools import product
from struct import Struct

from check_rdp_vi_fetch import union
from pi_serial_phase import SENTINEL, VIDEO, phase_packet


SIZES = (128, 160, 256, 512, 1024, 2048, 2528, 2560, 4096)
OFFSETS = (192, 0)
AGES = (-224, -48, 48, 224)
MODES = ("basis", "sham", "word")
HEADER = Struct(">8I")
ROW = Struct(">56I")
COUNT = 2 * len(SIZES) * len(OFFSETS) * len(VIDEO) * (1 + 2 * len(AGES))
TIMING_FLAG = 0x80
HEADER_FIELDS = "code cause_code issue_pc live_address stack_top cases row_words limit".split()
ROW_FIELDS = """sequence repeat visible offset bytes observer failed age_from_anchor delay expected setup_beam h_start
mask_before mask_after cpu_before cpu_after mi_before pi_before ri_before ri_after
irq_mi irq_pi irq_cause dram_end cart_end ack_mi ack_pi ack_cause hash mismatches guards
ai_len_before ai_status_before ai_len_after ai_status_after
length_arg age_arg word_address beam_limit edge_lo edge_hi issue_lo issue_hi beam_before beam_after
clear_count set_count cause_clear cause_set before_lo cause_before_word read_lo value read_hi
cause_after_word after_hi""".split()


def delta(value, reference):
    ticks = (value - reference) & 0xFFFFFFFF
    return ticks if ticks < 0x80000000 else ticks - 0x100000000


def absolute_difference(later, earlier):
    return [delta(later[0], earlier[1]), delta(later[1], earlier[0])]


def difference(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode_grant(header, payload):
    if len(payload) != HEADER.size + COUNT * ROW.size or header[5] > COUNT:
        raise ValueError(f"unexpected PI grant packet size {len(payload)}")
    meta = dict(zip(HEADER_FIELDS, HEADER.unpack_from(payload), strict=True))
    if (meta["cases"], meta["row_words"]) not in ((0, 0), (COUNT, ROW.size // 4)):
        raise ValueError("unexpected PI grant row count or shape")
    rows = []
    for words in ROW.iter_unpack(payload[HEADER.size:]):
        if len(rows) == header[5]:
            break
        r = dict(zip(ROW_FIELDS, words, strict=True))
        if r["visible"] >= len(VIDEO) or r["observer"] >= len(MODES):
            raise ValueError("unexpected PI grant treatment")
        issue = [r["issue_lo"], r["issue_hi"]]
        edge = [r["clear_count"], r["set_count"]]
        tap = [r["read_lo"], r["read_hi"]]
        r.update(video=VIDEO[r["visible"]], mode=MODES[r["observer"]],
                 age_from_anchor=delta(r["age_from_anchor"], 0),
                 issue=issue, ip2_edge=edge, word_aperture=tap,
                 phase=absolute_difference(issue, [r["edge_lo"], r["edge_hi"]]),
                 issue_to_ip2=absolute_difference(edge, issue),
                 issue_to_word=absolute_difference(tap, issue),
                 word_minus_ip2=absolute_difference(tap, edge))
        rows.append(r)
    result = phase_packet(header, rows)
    result.update(meta)
    result.update(launch_line=header[11], issue_delay=header[12])
    return result


def row_key(row):
    return (row["repeat"], row["offset"], row["bytes"], row["video"], row["mode"], row["age_from_anchor"])


def grant_issues(data):
    expected = set()
    for repeat, off, size, video in product(range(2), OFFSETS, SIZES, VIDEO):
        expected.add((repeat, off, size, video, "basis", 0))
        expected.update((repeat, off, size, video, mode, age) for mode, age in product(MODES[1:], AGES))
    problems = []
    if (data["failed"] & ~TIMING_FLAG, data["tv"], data["complete"], data["unexpected"]) != (0, 1, COUNT, 0):
        problems.append(f"Guest flags {data['failed']:#x}, {data['complete']}/{COUNT} complete")
    keys = {row_key(row) for row in data["trials"]}
    if keys != expected or len(keys) != len(data["trials"]):
        problems.append("Missing or repeated PI grant treatment")
    if data["dest"] & 511 or data["source_base"] & 511 or data["issue_pc"] & 3:
        problems.append("PI grant memory placement disagrees with the header")
    if any(r["sequence"] != n or r["failed"] & ~TIMING_FLAG for n, r in enumerate(data["trials"], 1)):
        problems.append("A PI grant arm failed or its sequence was corrupted")
    return problems


def grant_timing_issues(data):
    return [f"Guest timing mismatch in PI grant arm {row_key(row)}"
            for row in data["trials"] if row["failed"] & TIMING_FLAG]


def paired(end, start):
    if end and start and (phase := intersection(end["phase"], start["phase"])):
        return dict(phase=phase, signed=difference(end["issue_to_ip2"], start["issue_to_ip2"]),
                    ri_before=[start["ri_before"], end["ri_before"]],
                    ri_after=[start["ri_after"], end["ri_after"]])
    return None


def grant_summary(data, reference=None):
    rows = {row_key(row): row for row in data["trials"]}
    reference_rows = {row_key(row): row for row in reference["trials"]} if reference else {}
    groups, contrasts, slopes, timing_matches = {}, {}, {}, {}
    for off, size in product(OFFSETS, SIZES):
        blank_visible = []
        for repeat in range(2):
            pair = paired(rows.get((repeat, off, size, "visible", "basis", 0)),
                          rows.get((repeat, off, size, "blank", "basis", 0)))
            blank_visible.append(pair)
        contrasts[f"{off}/{size}"] = blank_visible
        for video in VIDEO:
            cell = [r for k, r in rows.items() if k[1:4] == (off, size, video)]
            if not cell:
                continue
            basis = [r for r in cell if r["mode"] == "basis"]
            words = [r for r in cell if r["mode"] == "word"]
            taps = [dict(repeat=r["repeat"], age=r["age_from_anchor"], word=r["value"],
                         issue_to_word=r["issue_to_word"], word_minus_ip2=r["word_minus_ip2"],
                         cause_before_word=r["cause_before_word"], cause_after_word=r["cause_after_word"],
                         relative_to_sham=paired(r, rows.get((*row_key(r)[:4], "sham", r["age_from_anchor"]))))
                    for r in words]
            published_before = sum(r["value"] == r["expected"] and not r["cause_after_word"] & 0x400
                                   for r in words)
            still_old_after = sum(r["value"] == SENTINEL and bool(r["cause_before_word"] & 0x400)
                                  for r in words)
            groups[f"{off}/{size}/{video}"] = dict(
                basis_ip2=union([r["issue_to_ip2"] for r in basis]) if basis else None,
                basis_rows=len(basis), word_rows=len(words), published_before_ip2=published_before,
                sentinel_after_ip2=still_old_after, taps=taps,
            )
            if off == 192:
                slopes[f"{size}/{video}/192-minus-aligned"] = [
                    paired(rows.get((n, 192, size, video, "basis", 0)),
                           rows.get((n, 0, size, video, "basis", 0))) for n in range(2)]
    for off, video, lengths in product(OFFSETS, VIDEO, ((128, 160), (160, 256), (128, 256), (256, 512),
                                                         (512, 1024), (1024, 2048), (2048, 2560),
                                                         (2528, 2560), (2560, 4096))):
        short, long = lengths
        slopes[f"{off}/{video}/{short}-{long}"] = [
            paired(rows.get((n, off, long, video, "basis", 0)), rows.get((n, off, short, video, "basis", 0)))
            for n in range(2)]
    for k, r in rows.items():
        if k in reference_rows and (pair := paired(r, reference_rows[k])):
            timing_matches["/".join(map(str, k))] = pair
    return dict(complete=data["complete"], functional_issues=grant_issues(data),
                timing_issues=grant_timing_issues(data),
                groups=groups, visible_minus_blank=contrasts, service_contrasts=slopes,
                reference_contrasts=timing_matches)
