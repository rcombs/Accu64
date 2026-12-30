#!/usr/bin/env python3
"""Prepare and capture header-only #1355 PI timing comparisons."""

import argparse
from hashlib import sha256
import importlib.util
import os
from pathlib import Path
import re
import subprocess
import sys
from unittest.mock import patch

from scope_mailbox import configure, selection

ARMS = {
    "base": bytes.fromhex("80371240"),
    "lat": bytes.fromhex("80371250"),
    "pwd": bytes.fromhex("80371a40"),
    "both": bytes.fromhex("80371a50"),
    "odd": bytes.fromhex("80371241"),
}
SCOPE = (1355, 0x24)
CONTINUOUS_SCOPE = (1355, 0x31)
DOMAIN_ROWS = {130: "lat", 131: "pwd", 132: "pgs", 133: "rls"}


def image(template, arm, selected, scope=SCOPE):
    if selection(template) != (0, 0):
        raise ValueError("The reference ROM must have an unselected Accu64 footer")
    if selected:
        template = configure(template, *scope)
    return ARMS[arm] + template[4:]


def load_runner(path):
    # Reuse the active fixture's receiver authentication, power sequence,
    # boot checks and packet capture without changing the shared runner.
    sys.path.insert(0, str(path.parent))
    spec = importlib.util.spec_from_file_location("capture_scope", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def entry_readbacks(scope, session, timeout, header):
    session.expect(re.compile(rb"ACCU64/1 STARTUP [^\n]*\n"), timeout)
    session.send("CONFIG")
    session.expect(re.compile(rb"ACCU64/1 CONFIG SKIP[^\n]*\n"), timeout)
    rows = {}
    for generation, (test_id, register) in enumerate(DOMAIN_ROWS.items(), 1):
        start = len(session.text)
        session.send(f"RUN {test_id}")
        end = session.expect(re.compile(fr"ACCU64/1 END {generation}\n".encode()), timeout, start)
        [(recorded_generation, batch)] = scope.batches(session.text[start:end.end()].decode("ascii", "replace"))
        kind, words, name = batch[test_id]
        if recorded_generation != generation or kind != "OBSERVED" or name != f"boot.entry.pi_dom1_{register}":
            raise ValueError(f"Missing ELF-entry PI_{register.upper()} snapshot")
        rows[register] = words[0]
    expected = {"lat": header[3], "pwd": header[2], "pgs": header[1] & 0x0f, "rls": (header[1] >> 4) & 3}
    return {"pi_domain1": rows, "pi_expected": expected, "pi_matches_header": rows == expected}


def capture(args, template):
    if args.timeout <= 0:
        raise ValueError("The capture timeout must be positive")
    selected = args.mode == "cold"
    rom = args.rom.read_bytes()
    if rom != image(template, args.arm, selected, args.selection):
        raise ValueError("ROM differs from the exact big-endian header arm and reference body or footer")
    if len(args.eeprom.read_bytes()) != 512:
        raise ValueError("Use an isolated 4 Kbit EEPROM seed")
    if sha256(args.request.read_bytes()).hexdigest() != args.request_sha256:
        raise ValueError("Handoff revision changed before capture")
    scope = load_runner(args.scope_runner)
    from sc64_link import upload_args

    scope.require_lease()
    args.output.mkdir()
    scope.handle_termination()
    digest = sha256(rom).hexdigest()
    receipt = {
        "mode": args.mode, "arm": args.arm, "header": rom[:4].hex(),
        "rom": digest, "template": sha256(template).hexdigest(),
        "seed": sha256(args.eeprom.read_bytes()).hexdigest(), "addressed_sha256": args.request_sha256,
        "receiver": scope.RECEIVER[2], "receiver_versions": scope.RECEIVER[:2],
        "boot": "SummerCart64 ROM-direct NTSC Expansion Pak",
    }

    def verified_upload(path, *, save_type, save):
        readback = args.output / "cart-readback.z64"
        commands = (upload_args(path, True, save_type, save), ("dump", 0, hex(len(rom)), readback))
        with (args.output / "upload.txt").open("wb") as log:
            for command in commands:
                subprocess.run(scope.deployer_args(*command), stdout=log, stderr=subprocess.STDOUT,
                               timeout=90, check=True)
        actual = readback.read_bytes()
        if actual != rom:
            raise ValueError("SC64 readback differed from the input ROM before power-on")
        receipt["cart_readback_sha256"] = sha256(actual).hexdigest()
        readback.unlink()

    # A custom deployer selects the ordinary separate upload/debug path.
    # Read back the cart between those operations, while the N64 is off.
    environment = {"SC64_DEPLOYER": str(args.deployer), "SC64_PORT": args.port}
    with patch.dict(os.environ, environment), patch.object(scope, "upload", verified_upload):
        with scope.capture_timing(args.output) as seconds, scope.boot(args, seconds) as (session, off_seconds):
            with scope.stage(seconds, "snapshot"):
                result = (scope.cold_scope(args, session, args.selection) if selected
                          else entry_readbacks(scope, session, args.timeout, rom[:4]))
            flags = scope.BOOT.search(session.text)
            if flags is None or int(flags[1], 16) != 0x800000 or int(flags[3], 16) & 0xffff00 != 0x10000:
                raise ValueError("Expected NTSC Expansion Pak boot flags")
            receipt.update(result, boot_flags=[value.decode("ascii") for value in flags.groups()],
                           off_seconds=off_seconds)
            scope.write_json(args.output / "receipt.json", receipt)
    if selected and receipt["mailbox"]["status"]:
        raise ValueError(f"BCD1 mailbox status {receipt['mailbox']['status']}")
    print(f"Saved {args.arm} {args.mode} receipt to {args.output}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prepare = commands.add_parser("prepare")
    prepare.add_argument("template", type=Path)
    prepare.add_argument("output", type=Path)
    run = commands.add_parser("capture")
    run.add_argument("mode", choices=("cold", "entry"))
    run.add_argument("arm", choices=ARMS)
    for name in ("template", "rom", "output"):
        run.add_argument(name, type=Path)
    for option in ("eeprom", "request", "scope-runner", "deployer"):
        run.add_argument(f"--{option}", type=Path, required=True)
    run.add_argument("--request-sha256", required=True)
    run.add_argument("--port", required=True)
    run.add_argument("--timeout", type=int, default=120)
    for command in (prepare, run):
        profiles = command.add_mutually_exclusive_group()
        profiles.add_argument("--continuous", action="store_true", help="select the continuous Count #1355/0x31 scope")
        profiles.add_argument("--handoff", choices=("forward", "reverse"), help="select the BFH1 copy replay order")
    args = parser.parse_args()
    if args.handoff:
        args.selection = (1355, {"forward": 0x4d, "reverse": 0x4e}[args.handoff])
    else:
        args.selection = CONTINUOUS_SCOPE if args.continuous else SCOPE
    try:
        template = args.template.read_bytes()
        if args.command == "prepare":
            if selection(template) != (0, 0):
                raise ValueError("Use the unselected BCD1 diagnostic ROM as the template")
            args.output.mkdir()
            for arm in ARMS:
                for mode in ("cold", "entry"):
                    (args.output / f"{mode}-{arm}.z64").write_bytes(
                        image(template, arm, mode == "cold", args.selection))
        else:
            for path in ("template", "rom", "output", "eeprom", "request", "scope_runner", "deployer"):
                setattr(args, path, getattr(args, path).resolve(strict=path != "output"))
            capture(args, template)
    except (OSError, ValueError, RuntimeError, EOFError, KeyError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
