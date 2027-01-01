#!/usr/bin/env python3
"""Decode PDS1 and PDS2 PI replies, publication and independent IRQ observations."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct, iter_unpack

try:
    from .check_pi_bulk_status_poll import check_source
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_bulk_status_poll import check_source
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">35I")
ROWS = {1: Struct(">46I"), 2: Struct(">48I"), 3: Struct(">48I"), 4: Struct(">48I")}
PORTS = ("dry", "PI_STATUS", "PI_DOM1_LAT", "VI_CURRENT", "MI_VERSION", "first RAM word", "Cause")
COMMAND_PORTS = PORTS + ("SP_STATUS", "DPC_CLOCK", "KSEG1 RAM", "clean KSEG0 miss", "hot KSEG0 hit")
ADDRESSES = (0, 0xa4600010, 0xa4600014, 0xa4400010, 0xa4300004, 0xa0480000, 0, 0xa4040010, 0xa4100010,
             0xa0640400, 0x80640400, 0x80640400)
GEOMETRIES = ((256, 0x12), (256, 0x13), (128, 0x12), (64, 0x12), (32, 0x12))
IRQ_ONLY_PAD = 96
SENTINEL = 0x2d7e2d7e


def delta(end, start):
    return (end - start + 0x80000000) % 0x100000000 - 0x80000000


def decode_row(w, pds2=False, command_ports=False):
    ports = COMMAND_PORTS if command_ports else PORTS
    case, count, age, port, flags = w[:5]
    if (port >= len(ports) or w[43] not in (0, 1) or
            (pds2 and (case >= len(GEOMETRIES) or (count, w[46]) != GEOMETRIES[case])) or
            (not pds2 and (count != 256 or port == 6))):
        raise ValueError("Unexpected PDS1 observer")
    if not flags and w[8] != ADDRESSES[port]:
        raise ValueError("PDS1 observer address differs from the specified port")
    fields = decode_observation(w, ports[port])
    if pds2:
        drain_bytes = min(count, 128)
        fields.update(case=case, bytes=count, drain_bytes=drain_bytes, terminal=drain_bytes == count,
                      pulse_width=w[46], completion_gate=w[47], irq_only=w[42] == IRQ_ONLY_PAD,
                      irq_positive_close=delta(w[21], w[15]) if w[43] else None)
    else:
        fields.update(pub_age=w[46] if len(w) > 46 else 0, pub_word=w[47] if len(w) > 46 else 0,
                      pub_open_count=delta(w[28], w[15]) if len(w) > 46 and w[46] else None,
                      pub_bracket=(delta(w[28], w[16]), delta(w[29], w[15]))
                      if len(w) > 46 and w[46] else None)
    return fields


def decode_observation(w, port):
    """Decode the common PDS load, packed Count stamps and terminal observations."""
    before, opening, returned, after = w[26], w[17], w[19], w[27]
    launch_open, launch_close = w[15:17]
    opening_half = 1 - delta(opening, before)
    close_half = delta(after, returned)
    launch_half = delta(w[14], w[13]) - 1
    return dict(port=port, active=bool(w[43]), pad=w[42], flags=w[4], prime_addr=w[6],
                launch=(launch_open, launch_close), launch_phase=(2 * (launch_open % 3) + launch_half) % 6,
                launch_stamps=w[13:17], age=w[2], ri=(w[9], w[38]), edge=w[24:26],
                launch_age=(delta(launch_open, w[25]), delta(launch_close, w[24])),
                prime=w[10:13], beam=w[44:46], read_stamps=(before, opening, returned, after),
                read_phase=(2 * (opening % 3) + opening_half + 1) % 6,
                read_open_cycles=2 * delta(opening, launch_open) + opening_half - launch_half,
                read_cycles=2 * delta(returned, opening) + close_half - opening_half,
                read_bracket=(delta(opening, launch_close), delta(returned, launch_open)),
                value=w[18], status=w[30:38], cause=w[22], irq=w[20:22],
                completion=(delta(w[20], launch_close), delta(w[21], launch_open)) if w[43] and w[20] else None,
                mismatches=w[39], guards=w[40], hash=w[41])


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2683 or mailbox["raw_magic"] not in ("PDS1", "PDS2"):
            raise ValueError("Expected the #2683 PI drain mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PDS1 packet")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    layout = ROWS.get(version)
    pds2 = magic == 0x50445332
    if ((magic, version) not in ((0x50445331, 1), (0x50445331, 2), (0x50445332, 3), (0x50445331, 4)) or
            stride != layout.size or profile not in (range(4, 7) if pds2 else range(4))):
        raise ValueError("Unsupported PI drain layout")
    size = HEADER.size + complete * layout.size
    if complete > expected or len(raw) < size or (version != 4 and len(raw) != size):
        raise ValueError("Invalid PDS1 payload length")
    if version == 4 and (profile or complete != expected):
        raise ValueError("Unexpected PDC1 compact extension")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("PDS1 mailbox profile mismatch")
    packet = dict(mailbox=mailbox, version=version, complete=complete, expected=expected, flags=flags, elapsed=elapsed,
                profile=profile, source=h[9], dest=h[10], prime=h[11], code=h[13], offer_pc=h[14],
                cause_pc=h[15], domain=h[18:22], video=h[27:30], read_pc=h[31],
                reference={256: h[32]}, expected_first_word=h[33], mi_version=h[34],
                rows=[decode_row(w, pds2) for w in layout.iter_unpack(raw[HEADER.size:size])])
    if version == 4:
        try:
            from .check_pi_command_cut import decode as decode_command, cuts_by_opening
        except ImportError:
            from check_pi_command_cut import decode as decode_command, cuts_by_opening
        command = decode_command(raw[size:])
        if command["profile"] != 0:
            raise ValueError("Expected PDC1 compact profile")
        command["summaries"] = list(cuts_by_opening(command))
        packet["command_cuts"] = command
    return packet


def launch_matches(a, b):
    return (a["launch_phase"] == b["launch_phase"] and a["ri"][0] == b["ri"][0] and
            max(a["launch_age"][0], b["launch_age"][0]) <= min(a["launch_age"][1], b["launch_age"][1]))


def pairs(packet):
    by_slot = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"] and not r["pub_age"] and r["port"] != "first RAM word":
            by_slot[r["pad"]][r["active"], r["port"]] = r
    for pad, rows in sorted(by_slot.items()):
        for port in PORTS[1:5]:
            active, idle, dry = rows.get((True, port)), rows.get((False, port)), rows.get((True, "dry"))
            if not active or not idle or not dry:
                continue
            p = dict(pad=pad, port=port, open_cycles=active["read_open_cycles"],
                     read_cycles=active["read_cycles"], active_phase=active["read_phase"],
                     idle_phase=idle["read_phase"], active_minus_idle_open=active["read_open_cycles"] -
                     idle["read_open_cycles"])
            if active["read_phase"] == idle["read_phase"] and launch_matches(active, idle):
                p["active_minus_idle_reply"] = active["read_cycles"] - idle["read_cycles"]
            if launch_matches(active, dry) and active["read_open_cycles"] == dry["read_open_cycles"]:
                alo, ahi = active["completion"]
                dlo, dhi = dry["completion"]
                p["active_minus_dry_irq"] = [alo - dhi, ahi - dlo]
            yield p


def publication(packet):
    rows = [r for r in packet["rows"] if r["port"] == "first RAM word" and not r["flags"]]
    old = [r for r in rows if r["value"] == SENTINEL]
    changed = [r for r in rows if r["value"] != SENTINEL]
    # A CPU tap establishes an old value by its opening and a visible
    # value by its return. Keep split observations rather than tightening
    # a hardware interval across different observer visits.
    return dict(last_old=max((r["read_bracket"][0] for r in old), default=None),
                first_changed=min((r["read_bracket"][1] for r in changed), default=None),
                old_visits=len(old), changed_visits=len(changed))


def publication_pairs(packet):
    rows = {(r["pad"], r["pub_age"], r["port"]): r for r in packet["rows"] if r["pub_age"] and not r["flags"]}
    for (pad, age, port), r in sorted(rows.items()):
        dry = rows.get((pad, age, "dry"))
        if port != "dry" and dry and launch_matches(r, dry):
            yield dict(pad=pad, target=port, age=age, ram=r["pub_word"], dry_ram=dry["pub_word"],
                       gate=r["pub_bracket"], dry_gate=dry["pub_bracket"],
                       open_count=r["pub_open_count"], dry_open_count=dry["pub_open_count"],
                       same_open_count=r["pub_open_count"] == dry["pub_open_count"])


def length_pairs(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        if not row["flags"] and not row["irq_only"]:
            groups[row["case"], row["pad"]][row["active"], row["port"]] = row
    for (case, pad), rows in sorted(groups.items()):
        cause = rows.get((True, "Cause"))
        for port in ("PI_STATUS", "VI_CURRENT", "MI_VERSION"):
            active, idle = rows.get((True, port)), rows.get((False, port))
            if not active or not idle:
                continue
            same_open = (active["read_open_cycles"] == idle["read_open_cycles"] and
                         active["read_phase"] == idle["read_phase"])
            p = dict(case=case, bytes=active["bytes"], drain_bytes=active["drain_bytes"],
                     terminal=active["terminal"], pulse_width=active["pulse_width"],
                     port=port, pad=pad, opening=active["read_open_cycles"],
                     active_reply=active["read_cycles"], idle_reply=idle["read_cycles"],
                     active_value=active["value"], idle_value=idle["value"])
            if same_open and launch_matches(active, idle):
                p["signed_reply"] = active["read_cycles"] - idle["read_cycles"]
            if cause and active["read_open_cycles"] == cause["read_open_cycles"] and launch_matches(active, cause):
                p["independent_cause"] = cause["value"]
            yield p


def check_payload_lengths(packet, rom):
    source = packet["source"] - 0x10000000
    lengths = sorted({length for length, _ in GEOMETRIES})
    hashes = {}
    expected = 2166136261
    prior = 0
    for length in lengths:
        for word, in iter_unpack(">I", rom[source + prior:source + length]):
            expected = ((expected ^ word) * 16777619) & 0xffffffff
        hashes[length] = expected
        prior = length
    for row in packet["rows"]:
        if row["active"] and not row["flags"] and row["hash"] != hashes[row["bytes"]]:
            raise ValueError(f"PI drain payload hash differs from the {row['bytes']}-byte ROM slice")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    clean = True
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.rom:
            rom = args.rom.read_bytes()
            check_source(p, rom, lengths=(256,))
            i = p["source"] - 0x10000000
            if int.from_bytes(rom[i:i + 4], "big") != p["expected_first_word"]:
                raise ValueError("Cartridge first word differs from the captured reference")
            if p["version"] == 3:
                check_payload_lengths(p, rom)
        clean &= p["complete"] == p["expected"] and not p["flags"] and bool(p["complete"])
        if command := p.get("command_cuts"):
            clean &= command["complete"] == command["expected"] and not command["flags"]
        if p["mailbox"]:
            kind, value, lower, upper = p["mailbox"]["result"]
            clean &= kind in (1, 8) and lower <= value <= upper
        if args.json:
            if p["version"] == 3:
                print(json.dumps(dict(path=str(path), **p, contrasts=list(length_pairs(p)),
                                      quiet_irq=[r for r in p["rows"] if r["irq_only"]])))
            else:
                print(json.dumps(dict(path=str(path), **p, contrasts=list(pairs(p)),
                                      publication=publication(p), publication_pairs=list(publication_pairs(p)))))
        else:
            ram = f", RAM {publication(p)}" if p["version"] != 3 else ""
            print(f"{path}: {p['complete']}/{p['expected']} flags={p['flags']:#x} "
                  f"{p['elapsed'] / 46875:.3f} ms{ram}")
            for row in p["rows"]:
                if row["flags"]:
                    print(f"  pad={row['pad']} {row['port']} active={row['active']} "
                          f"flags={row['flags']:#x} open/reply={row['read_open_cycles']}/{row['read_cycles']} "
                          f"value={row['value']:#x} status={row['status']} irq={row['irq']}")
    return int(args.check and not clean)


if __name__ == "__main__":
    raise SystemExit(main())
