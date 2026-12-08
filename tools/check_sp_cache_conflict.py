#!/usr/bin/env python3
"""Check cached SH visibility around a same-index access and normal SP completion."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER, ROW = struct.Struct(">8I"), struct.Struct(">68I")
VISITS, MODES = 4, 2
OLD, NEW, ALIAS = 0x719435b2, 0x71946a1d, 0x5f7829ad
TAIL = [0xbedc4207, 0x182fa590, 0x4de07631]
SP, SI = 1, 2


def delta(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def difference(a, b):
    return [delta(a[0], b[1]), delta(a[1], b[0])]


def bracket(pair):
    return delta(pair[1], pair[0]) >= 0


def si_event(w, key):
    issue, raw, ack = list(w[:2]), list(w[2:4]), list(w[4:6])
    if (not all(map(bracket, (issue, raw, ack))) or delta(raw[1], issue[0]) < 0
            or delta(ack[0], raw[1]) < 0 or not w[6] & 0x1000 or w[7] & SI):
        raise ValueError(f"{key}: SI issue, edge or ACK")
    return dict(issue=issue, raw=raw, ack=ack, status=w[6], after_ack=w[7],
                issue_to_raw=difference(raw, issue))


def sp_event(w, source, expected, key):
    release, raw, read, ack = list(w[:2]), list(w[2:4]), list(w[4:6]), list(w[17:19])
    mi, status, mem, dram, length, pc, backing = w[6:13]
    payload, after_ack = list(w[13:17]), w[19]
    if (not all(map(bracket, (release, raw, read, ack))) or delta(raw[1], release[0]) < 0
            or delta(read[0], raw[1]) < 0 or delta(ack[0], read[1]) < 0 or not mi & SP or after_ack & SP):
        raise ValueError(f"{key}: SP release, raw observation or ACK")
    if ((status & 0x4f, mem, dram, length, pc & 0xffc) != (0x43, 0x6d0, source + 16, 0xff8, 0x28)
            or backing != expected or payload != [expected, *TAIL]):
        raise ValueError(f"{key}: SP terminal state or payload ({status:#x}, {mem:#x}, {dram:#x}, "
                         f"{length:#x}, {pc:#x}, {backing:#x}, {payload})")
    return dict(release=release, raw=raw, read=read, ack=ack, mi=mi, status=status, mem=mem, dram=dram,
                rd_len=length, pc=pc, backing=backing, payload=payload, after_ack=after_ack,
                release_to_raw=difference(raw, release), raw_to_read=difference(read, raw))


def decode(data):
    if len(data) != HEADER.size + VISITS * MODES * ROW.size:
        raise ValueError(f"Unexpected SP/cache packet size {len(data)}")
    magic, version, ready, errors, complete, source, control, conflict = HEADER.unpack_from(data)
    if (magic, version, ready, errors, complete) != (0x53434331, 1, 1, 0, VISITS * MODES):
        raise ValueError(f"Invalid setup {errors:#x}, {complete} complete")
    if source & 8191 or (conflict, control) != (source + 8192, source + 8208):
        raise ValueError("Unexpected cache-index geometry")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, collide, error = w[:3]
        key = (visit, "conflict" if collide else "different_index")
        if (visit, collide) != divmod(index, MODES) or error:
            raise ValueError(f"{key}: visit order or guard {error:#x}")
        wr, rd = si_event(w[3:11], key), si_event(w[11:19], key)
        initial, sh_lo, sh_hi, store_backing, cached, load_lo, load_hi, alias, load_backing = w[19:28]
        expected = NEW if collide else OLD
        if (initial, store_backing, cached, alias, load_backing) != (OLD, OLD, NEW, ALIAS, expected):
            raise ValueError(f"{key}: cached SH or backing around the controlled load")
        before = sp_event(w[28:48], source, OLD, key)
        after = sp_event(w[48:68], source, expected, key)
        order = (wr["ack"][1], rd["issue"][0], rd["ack"][1], sh_lo, sh_hi,
                 before["release"][0], before["ack"][1], load_lo, load_hi, after["release"][0])
        if any(delta(b, a) < 0 for a, b in zip(order, order[1:])):
            raise ValueError(f"{key}: SI, SH, conflict and SP chronology")
        rows.append(dict(visit=visit, mode=key[1], wr64b=wr, rd64b=rd, store=[sh_lo, sh_hi],
                         backing_after_store=store_backing, cached_after_store=cached,
                         access=[load_lo, load_hi], accessed_value=alias, backing_after_access=load_backing,
                         before=before, after=after,
                         rd_issue_to_first_sp=difference(before["raw"], rd["issue"]),
                         store_to_first_sp=difference(before["raw"], [sh_lo, sh_hi]),
                         access_to_second_sp=difference(after["raw"], [load_lo, load_hi])))
    signed = []
    for visit in range(VISITS):
        sham, tested = rows[2 * visit:2 * visit + 2]
        sham_access, tested_access = [delta(*reversed(r["access"])) for r in (sham, tested)]
        signed.append(dict(visit=visit, access=tested_access - sham_access,
            first_sp=difference(tested["before"]["release_to_raw"], sham["before"]["release_to_raw"]),
            second_sp=difference(tested["after"]["release_to_raw"], sham["after"]["release_to_raw"])))
    return dict(sha256=sha256(data).hexdigest(), source=source, control=control, conflict=conflict,
                rows=rows, conflict_minus_different_index=signed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n")
        print(f"{len(result['rows'])} matched cached-store and SP completion arms")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
