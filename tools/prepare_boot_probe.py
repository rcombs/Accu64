#!/usr/bin/env python3
"""Prepare the optional Accu64 snapshot at entry to libdragon's dev IPL3."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile


SDK = "e356bf3f56f7afbf7e5246329562f145965cfdfc"
OFFSET = 0x10
STAMP = 0x4149504c
FIELDS = (
    "count_begin", "cp0_status", "cp0_cause", "ri_select", "vi_control", "vi_current",
    "mi_intr", "mi_mask", "dpc_status", "pi_status", "count_end",
)
MMIO = {
    "ri_select": 0xa470000c, "vi_control": 0xa4400000, "vi_current": 0xa4400010,
    "mi_intr": 0xa4300008, "mi_mask": 0xa430000c, "dpc_status": 0xa410000c,
    "pi_status": 0xa4600010,
}
CP0 = {"cp0_status": 12, "cp0_cause": 13, "count_end": 9}
FIELD_COMMENTS = {
    "count_begin": "Count after the dev trampoline and before Stage 1 resets it.",
    "cp0_status": "CPU mode inherited at Stage 1 entry, before the SDK configures it.",
    "cp0_cause": "CPU pending and exception bits before Stage 1 clears Cause.",
    "ri_select": "Input to the non-iQue RDRAM init decision. Zero selects calibration.",
    "vi_control": "Incoming scanout mode before Stage 1 changes the boot environment.",
    "vi_current": "Beam position and field before initialization. Pair with VI_CONTROL.",
    "mi_intr": "Latched device sources before the SDK acknowledges boot interrupts.",
    "mi_mask": "Incoming MI enable bits. Pair with pending sources and CP0 Cause.",
    "dpc_status": "Incoming command queue and busy state from the preceding launch path.",
    "pi_status": "PI activity after the dev payload transfer and before debug transport detection.",
    "count_end": "End of the early scan. Subtract count_begin modulo 2^32.",
}


def probe_assembly():
    lines = [".set push", ".set noreorder", "mfc0 $k1,$9", "lui $k0,0xa400", "nop", "nop"]
    for slot, name in enumerate(FIELDS, start=1):
        if name in CP0:
            lines.extend([f"mfc0 $k1,${CP0[name]}", "nop", "nop"])
        elif name in MMIO:
            address = MMIO[name]
            lines.extend([f"lui $k1,{address >> 16:#x}", f"lw $k1,{address & 0xffff:#x}($k1)"])
        lines.append(f"sw $k1,{OFFSET + slot * 4:#x}($k0)")
    lines.extend(["sync", f"lui $k1,{STAMP >> 16:#x}", f"ori $k1,$k1,{STAMP & 0xffff:#x}",
                  f"sw $k1,{OFFSET:#x}($k0)", "sync", ".set pop"])
    return lines


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Expected one pinned IPL3 source location {old!r}")
    return source.replace(old, new)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def prepare(sdk, output):
    revision = subprocess.check_output(["git", "-C", sdk, "rev-parse", "HEAD"], text=True).strip()
    if revision != SDK:
        raise ValueError(f"Expected libdragon {SDK}, found {revision}")
    output.mkdir()
    export = subprocess.check_output(["git", "-C", sdk, "archive", SDK, "boot"])
    with tarfile.open(fileobj=io.BytesIO(export)) as archive:
        archive.extractall(output, filter="data")
    boot = output / "boot"
    first, last = boot / "ipl3.c", boot / "loader.c"
    old = {path.name: digest(path.read_bytes()) for path in (first, last)}
    lines = probe_assembly()
    inline = "    asm volatile (\n" + "".join(f'        "{line}\\n"\n' for line in lines) + "    );\n"
    anchor = '    asm ("li $sp, %0"'
    first.write_text(replace_once(first.read_text(), anchor, inline + anchor))
    loader = replace_once(last.read_text(), "*SP_RSP_ADDR = 0xA4000010;", "*SP_RSP_ADDR = 0xA4000040;")
    loader = replace_once(loader, "*SP_RD_LEN = 4096-16-1;", "*SP_RD_LEN = 4096-64-1;")
    last.write_text(loader)
    # This is also useful for verifying the observer instruction sequence without
    # a full SDK build or running a ROM.
    (output / "observer.S").write_text(".text\n" + "\n".join(lines) + "\n")
    return dict(sdk=SDK, source_before=old,
                source_after={path.name: digest(path.read_bytes()) for path in (first, last)},
                fields=list(FIELDS), offset=OFFSET, bytes=4 * (len(FIELDS) + 1),
                scope="After the normal libdragon dev trampoline, before stage1 initialization")


def build(output, n64_inst, make):
    boot = output / "boot"
    image = boot / "bin/ipl3_dev.z64"
    original = image.read_bytes()
    signed_trampoline = original[0x40:0x1000]
    subprocess.run([make, "-C", boot, f"N64_INST={n64_inst.resolve()}", "PROD=0", "COMPAT=0"],
                   stdout=2, check=True)
    data = image.read_bytes()
    if data == original or data[0x40:0x1000] != signed_trampoline:
        raise ValueError("Expected a new dev image with the original signed libdragon trampoline")
    return dict(image=str(image.resolve()), sha256=digest(data),
                unchanged_trampoline_sha256=digest(signed_trampoline))


def prepare_app(project, output):
    """Add the optional report rows to a disposable copy of Accu64."""
    app = output / "app"
    shutil.copytree(project / "src", app / "src")
    shutil.copyfile(project / "Makefile", app / "Makefile")
    src = app / "src"
    boot = src / "boot.c"
    original = boot.read_text()
    header = [
        f"static uint32_t stage1_words[{len(FIELDS) + 1}];",
        "",
        "static void capture_stage1(void)",
        "{",
        f"    const volatile uint32_t *dmem = (const volatile uint32_t *)0x{0xa4000000 + OFFSET:08x};",
        "    for (unsigned i = 0; i < sizeof(stage1_words) / sizeof(stage1_words[0]); ++i)",
        "        stage1_words[i] = dmem[i];",
        "}",
        "",
        "/* Checks that Stage 3 retained the early DMEM record through the ELF handoff. */",
        "static void test_stage1_stamp(struct accu_result *result)",
        "{",
        f"    accu_exact(result, stage1_words[0], 0x{STAMP:08x});",
        "}",
    ]
    rows = ['    {170, "boot.stage1.stamp", test_stage1_stamp},']
    for slot, name in enumerate(FIELDS, start=1):
        header.extend([
            "",
            f"/* {FIELD_COMMENTS[name]} */",
            f"static void test_stage1_{name}(struct accu_result *result)",
            "{",
            f"    if (stage1_words[0] == 0x{STAMP:08x})",
            f"        accu_observe(result, stage1_words[{slot}]);",
            "    else",
            "        accu_skip(result, 3);",
            "}",
        ])
        rows.append(f'    {{{170 + slot}, "boot.stage1.{name}", test_stage1_{name}}},')
    (src / "boot_stage1_report.inc").write_text("\n".join(header) + "\n")
    source = replace_once(original, "#include <stdint.h>\n",
                          '#include <stdint.h>\n#include "boot_stage1_report.inc"\n')
    source = replace_once(source, "    runtime.stamp = runtime_stamp;\n",
                          "    runtime.stamp = runtime_stamp;\n    capture_stage1();\n")
    tail = "    {0},\n};"
    boot.write_text(replace_once(source, tail, "\n".join(rows) + "\n" + tail))
    return dict(source=str(app.resolve()), boot_sha256=digest(boot.read_bytes()),
                report_include_sha256=digest((src / "boot_stage1_report.inc").read_bytes()))


def decode(path):
    data = path.read_bytes()
    size = 4 * (len(FIELDS) + 1)
    if len(data) == size:
        snapshot = data
    elif len(data) >= OFFSET + size:
        snapshot = data[OFFSET:OFFSET + size]
    else:
        raise ValueError("Expected the retained 48-byte record or SP DMEM starting at offset zero")
    stamp, *values = struct.unpack(f">{len(FIELDS) + 1}I", snapshot)
    if stamp != STAMP:
        raise ValueError("Missing dev-IPL3 entry stamp")
    return dict(snapshot_sha256=digest(snapshot), words=dict(zip(FIELDS, values, strict=True)),
                count_span=(values[-1] - values[0]) & 0xffffffff)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    stage = actions.add_parser("prepare")
    stage.add_argument("sdk", type=Path)
    stage.add_argument("output", type=Path)
    stage.add_argument("--n64-inst", type=Path, help="Build the staged dev header with an installed SDK")
    stage.add_argument("--project", type=Path, help="Stage an Accu64 app with extra report rows 170–181")
    stage.add_argument("--make", default="gmake")
    actions.add_parser("decode").add_argument("packet", type=Path)
    args = parser.parse_args()
    if args.action == "decode":
        result = decode(args.packet)
    else:
        result = prepare(args.sdk, args.output)
        if args.n64_inst:
            result["build"] = build(args.output, args.n64_inst, args.make)
        if args.project:
            result["application"] = prepare_app(args.project, args.output)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
