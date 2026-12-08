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
LEGACY_STAMP = 0x4149504c
STAMP = 0x41495032
LEGACY_FIELDS = (
    "count_begin", "cp0_status", "cp0_cause", "ri_select", "vi_control", "vi_current",
    "mi_intr", "mi_mask", "dpc_status", "pi_status", "count_end",
)
FIELDS = (*LEGACY_FIELDS[:-1], "vi_h_sync", "vi_burst", "cp0_badvaddr", "count_end")
FORMATS = {LEGACY_STAMP: LEGACY_FIELDS, STAMP: FIELDS}
RECORD_BYTES = 4 * (len(FIELDS) + 1)
# SP DMA destinations and lengths must be multiples of eight bytes.
CLEAR_FROM = (OFFSET + RECORD_BYTES + 7) & ~7
STAMP_ID = 195
STAGE1_IDS = {name: 171 + i for i, name in enumerate(LEGACY_FIELDS)}
STAGE1_IDS.update(vi_h_sync=196, vi_burst=197, cp0_badvaddr=198)
ELF_IDS = {
    "count_begin": 101, "cp0_status": 102, "cp0_cause": 103, "ri_select": 135,
    "vi_control": 119, "vi_current": 123, "mi_intr": 109, "mi_mask": 110,
    "dpc_status": 118, "pi_status": 129, "vi_h_sync": 141, "vi_burst": 143,
    "cp0_badvaddr": 140, "count_end": 138, "vi_v_sync": 124, "vi_leap": 142,
}
MMIO = {
    "ri_select": 0xa470000c, "vi_control": 0xa4400000, "vi_current": 0xa4400010,
    "mi_intr": 0xa4300008, "mi_mask": 0xa430000c, "dpc_status": 0xa410000c,
    "pi_status": 0xa4600010, "vi_h_sync": 0xa440001c, "vi_burst": 0xa4400014,
}
CP0 = {"cp0_status": 12, "cp0_cause": 13, "count_end": 9, "cp0_badvaddr": 8}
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
    "vi_h_sync": "Incoming horizontal period at dev Stage 1 entry.",
    "vi_burst": "Incoming burst timing at dev Stage 1 entry.",
    "cp0_badvaddr": "Incoming BadVAddr after the dev trampoline.",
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


def export_boot(sdk, output):
    revision = subprocess.check_output(["git", "-C", sdk, "rev-parse", "HEAD"], text=True).strip()
    if revision != SDK:
        raise ValueError(f"Expected libdragon {SDK}, found {revision}")
    output.mkdir()
    export = subprocess.check_output(["git", "-C", sdk, "archive", SDK, "boot"])
    with tarfile.open(fileobj=io.BytesIO(export)) as archive:
        archive.extractall(output, filter="data")
    return output / "boot"


def prepare(sdk, output):
    boot = export_boot(sdk, output)
    first, last = boot / "ipl3.c", boot / "loader.c"
    old = {path.name: digest(path.read_bytes()) for path in (first, last)}
    lines = probe_assembly()
    inline = "    asm volatile (\n" + "".join(f'        "{line}\\n"\n' for line in lines) + "    );\n"
    anchor = '    asm ("li $sp, %0"'
    first.write_text(replace_once(first.read_text(), anchor, inline + anchor))
    loader = replace_once(last.read_text(), "*SP_RSP_ADDR = 0xA4000010;",
                          f"*SP_RSP_ADDR = 0x{0xa4000000 + CLEAR_FROM:08X};")
    loader = replace_once(loader, "*SP_RD_LEN = 4096-16-1;",
                          f"*SP_RD_LEN = 4096-{CLEAR_FROM}-1;")
    last.write_text(loader)
    # This is also useful for verifying the observer instruction sequence without
    # a full SDK build or running a ROM.
    (output / "observer.S").write_text(".text\n" + "\n".join(lines) + "\n")
    return dict(sdk=SDK, source_before=old,
                source_after={path.name: digest(path.read_bytes()) for path in (first, last)},
                fields=list(FIELDS), offset=OFFSET, bytes=RECORD_BYTES, clear_from=CLEAR_FROM,
                scope="After the normal libdragon dev trampoline, before stage1 initialization")


def prepare_rdram(sdk, output):
    boot = export_boot(sdk, output)
    fixture = Path(__file__).resolve().parents[1] / "tests" / "boot_rdram"
    shutil.copyfile(fixture / "boot_capture.inc", boot / "boot_capture.inc")
    shutil.copyfile(fixture / "packet.h", boot / "boot_rdram_packet.h")
    stage1, layout = boot / "ipl3.c", boot / "ipl3_dev.ld"
    original = {path.name: digest(path.read_bytes()) for path in (stage1, layout)}
    anchor = '__attribute__((noreturn, section(".stage1")))'
    source = replace_once(stage1.read_text(), anchor, '#include "boot_capture.inc"\n\n' + anchor)
    source = replace_once(source, "    entropy_init();",
                          """    const uint32_t entry_count = C0_COUNT();
    const uint32_t ri_in = *RI_SELECT;
    const uint32_t entry_flags = (ipl2_romType << 24) | (ipl2_tvType << 16) |
                                 (ipl2_resetType << 8);
    entropy_init();""")
    source = replace_once(source, "if (!bbplayer && *RI_SELECT == 0) {\n        memsize = rdram_init(mem_bank_init);",
                          "if (!bbplayer && ri_in == 0) {\n        memsize = rdram_init(postpone_bank_clear);")
    clear = """        // Clear memory. Skip the first 0x400"""
    before, sep, tail = source.partition(clear)
    if not sep or source.count(clear) != 1:
        raise ValueError("Expected the original Stage 1 clear block")
    end = "    debugf(\"Total memory: \", memsize);"
    _, sep, after = tail.partition(end)
    if not sep:
        raise ValueError("Missing end of the original Stage 1 clear block")
    stage1.write_text(before + """    }
    const bool capture = !bbplayer && memsize >= PROBE_MIN_RDRAM;
    if (capture)
        capture_boot_rdram(memsize, ri_in, entry_count, entry_flags);

    // Preserve the usual low boot words and keep just the snapshot out of the clear.
    rsp_bzero_init(bbplayer);
    if (capture) {
        rsp_bzero_async(0xA0000400, PROBE_BASE - 0x400);
        rsp_bzero_async(0xA0000000 + PROBE_BASE + PROBE_RESERVED,
                        memsize - TOTAL_RESERVED_SIZE - PROBE_BASE - PROBE_RESERVED);
    } else if (memsize > 0x400 + TOTAL_RESERVED_SIZE) {
        rsp_bzero_async(0xA0000400, memsize - 0x400 - TOTAL_RESERVED_SIZE);
    }

""" + end + after)
    layout.write_text(replace_once(layout.read_text(), "        __stage2_end = .;",
                                   """        __stage2_end = .;
        build/ipl3.o (.accu_rdram_capture)"""))
    return dict(sdk=SDK, source_before=original,
                source_after={path.name: digest(path.read_bytes()) for path in (stage1, layout)},
                scope="Mapped RDRAM at Stage 1 before the SDK bulk clear")


def prepare_ipl3_timing(sdk, output):
    boot = export_boot(sdk, output)
    stage1, debug = boot / "ipl3.c", boot / "debug.c"
    original = {path.name: digest(path.read_bytes()) for path in (stage1, debug)}
    source = replace_once(stage1.read_text(), """    entropy_init();
    usb_init();
    debugf("Libdragon IPL3");
\x20\x20\x20\x20
    entropy_add(C0_COUNT());
    C0_WRITE_CAUSE(0);
    C0_WRITE_COUNT(0);
    C0_WRITE_COMPARE(0);
\tC0_WRITE_WATCHLO(0);""", """#ifndef NDEBUG
    /* The signed trampoline has already made DMEM and ROM available. */
    const uint32_t entry = C0_COUNT();
    extern const uint32_t accu64_ipl3_marker;
    const bool marker = io_read((uint32_t)&accu64_ipl3_marker) != 0;
#endif
    entropy_init();
    usb_init();
#ifndef NDEBUG
    if (marker)
        debugf("A64 IPL3 ENTRY: ", entry, C0_COUNT());
    else
#endif
        debugf("Libdragon IPL3");

    entropy_add(C0_COUNT());
    C0_WRITE_CAUSE(0);
#ifndef NDEBUG
    const uint32_t before_reset = C0_COUNT();
#endif
    C0_WRITE_COUNT(0);
    C0_WRITE_COMPARE(0);
    C0_WRITE_WATCHLO(0);
#ifndef NDEBUG
    const uint32_t after_reset = C0_COUNT();
#endif""")
    source = replace_once(source, '    debugf("Total memory: ", memsize);', """#ifndef NDEBUG
    if (marker)
        debugf("A64 IPL3 RAM: ", before_reset, after_reset, C0_COUNT(), memsize);
    else
#endif
        debugf("Total memory: ", memsize);""")
    source = replace_once(source, '    debugf("stage2 ", stage2_start, stage2_size);', """#ifndef NDEBUG
    if (marker)
        debugf("A64 IPL3 PI: ", C0_COUNT(), stage2_start, stage2_size);
    else
#endif
        debugf("stage2 ", stage2_start, stage2_size);""")
    stage1.write_text(source)
    with debug.open("a") as file:
        file.write("""
/* Read from the ROM aperture. The same-layout control sets this word to 0. */
const uint32_t accu64_ipl3_marker = 0x41434355;
""")
    return dict(sdk=SDK, source_before=original,
                source_after={path.name: digest(path.read_bytes()) for path in (stage1, debug)},
                scope="Development Stage 1, after the signed trampoline")


def prepare_count(sdk, output):
    boot = export_boot(sdk, output)
    stage, layout, loader = (boot / name for name in ("ipl3.c", "ipl3_dev.ld", "loader.c"))
    original = {path.name: digest(path.read_bytes()) for path in (stage, layout, loader)}
    # The unsigned payload normally starts with a dummy opcode. Leave the
    # signed trampoline intact and sample Count at the replacement word.
    layout.write_text(replace_once(layout.read_text(), "LONG(0x3044d236);", "LONG(0x401a4800);"))
    source = replace_once(stage.read_text(), '    asm ("li $sp, %0"', r'''    asm volatile (
        ".set push\n"
        ".set noreorder\n"
        "lui $k1,0xa400\n"
        "nop\n"
        "sw $k0,0x10($k1)\n"
        "mfc0 $k0,$11\n"
        "lui $t0,0xa440\n"
        "nop\n"
        "sw $k0,0x14($k1)\n"
        "mfc0 $k0,$13\n"
        "lw $t1,0($t0)\n"
        "lw $t2,16($t0)\n"
        "sw $k0,0x18($k1)\n"
        "sw $t1,0x1c($k1)\n"
        "sw $t2,0x20($k1)\n"
        "mfc0 $k0,$9\n"
        "nop\n"
        "nop\n"
        "sw $k0,0x24($k1)\n"
        ".set pop\n"
    );
    asm ("li $sp, %0"''')
    source = replace_once(source, "    C0_WRITE_COUNT(0);", r'''    asm volatile (
        ".set push\n"
        ".set noreorder\n"
        "lui $k1,0xa400\n"
        "mfc0 $k0,$9\n"
        "nop\n"
        "nop\n"
        "sw $k0,0x28($k1)\n"
        ".globl accu64_count_reset\n"
        "accu64_count_reset: mtc0 $zero,$9\n"
        "nop\n"
        "nop\n"
        "mfc0 $k0,$9\n"
        "nop\n"
        "nop\n"
        "sw $k0,0x2c($k1)\n"
        ".set pop\n"
        ::: "memory"
    );''')
    source = replace_once(source, "    int memsize;\n    bool bbplayer",
                          "    *(volatile uint32_t *)0xa400003c = *RI_SELECT;\n"
                          "    int memsize;\n    bool bbplayer")
    source = replace_once(source, "    *PI_WR_LEN = stage2_size-1;",
                          "    *(volatile uint32_t *)0xa4000030 = C0_COUNT();\n"
                          "    *PI_WR_LEN = stage2_size-1;")
    stage.write_text(source)
    source = replace_once(loader.read_text(), '    debugf("Hello from RDRAM ", __builtin_frame_address(0));',
                          '    *(volatile uint32_t *)0xa4000034 = C0_COUNT();\n'
                          '    *(volatile uint32_t *)0xa4000038 = 0x42434e31;\n'
                          '    debugf("Hello from RDRAM ", __builtin_frame_address(0));')
    source = replace_once(source, "*SP_RSP_ADDR = 0xA4000010;", "*SP_RSP_ADDR = 0xA4000040;")
    loader.write_text(replace_once(source, "*SP_RD_LEN = 4096-16-1;", "*SP_RD_LEN = 4096-64-1;"))
    return dict(sdk=SDK, source_before=original,
                source_after={path.name: digest(path.read_bytes()) for path in (stage, layout, loader)},
                scope="First instruction of the unsigned development IPL3 after the signed trampoline")


def prepare_mode_current(sdk, output):
    boot = export_boot(sdk, output)
    init, loader = boot / "rdram.c", boot / "loader.c"
    original = {path.name: digest(path.read_bytes()) for path in (init, loader)}
    # Keep the actual final calibrated write command. Readback reflects live
    # current and cannot recover the seed needed to restore the device.
    source = replace_once(init.read_text(), "    int total_memory = 0;",
                          "    volatile uint32_t *const saved = (void *)0xa4000010;\n"
                          "    saved[0] = 0x41554d31;\n"
                          "    saved[1] = 0;\n"
                          "    int total_memory = 0;")
    source = replace_once(source, "        chip_id += 2;",
                          "        saved[2 + (chip_id >> 1)] = byteswap32(0xc6 | CCVALUE(target_cc ^ 63));\n"
                          "        saved[1] |= 1u << (chip_id >> 1);\n"
                          "        chip_id += 2;")
    init.write_text(source)
    cleanup = replace_once(loader.read_text(), "*SP_RSP_ADDR = 0xA4000010;", "*SP_RSP_ADDR = 0xA4000028;")
    loader.write_text(replace_once(cleanup, "*SP_RD_LEN = 4096-16-1;", "*SP_RD_LEN = 4096-40-1;"))
    return dict(sdk=SDK, source_before=original,
                source_after={path.name: digest(path.read_bytes()) for path in (init, loader)},
                scope="Cold libdragon final automatic MODE command per mapped RDRAM device")


def count_control(output, n64_inst, header):
    symbols = subprocess.check_output(
        [n64_inst.resolve() / "bin/mips64-elf-nm", output / "boot/build/ipl3.elf"],
        text=True).splitlines()
    address, = (int(row.split()[0], 16) for row in symbols if row.endswith(" accu64_count_reset"))
    offset = address - 0xa4000040 + 0x1040
    raw = Path(header).read_bytes()
    if not 0x1040 < offset < 0x2000 or raw[offset:offset + 4] != bytes.fromhex("40 80 48 00"):
        raise ValueError("Unexpected Count reset instruction in the unsigned development IPL3")
    control = output / "ipl3-count-retain.z64"
    control.write_bytes(raw[:offset] + bytes(4) + raw[offset + 4:])
    return dict(image=str(control.resolve()), sha256=digest(control.read_bytes()), reset_offset=offset)


def timing_control(output, n64_inst, header):
    symbols = subprocess.check_output(
        [n64_inst.resolve() / "bin/mips64-elf-nm", output / "boot/build/ipl3.elf"],
        text=True).splitlines()
    address, = (int(row.split()[0], 16) for row in symbols
                if row.endswith(" accu64_ipl3_marker"))
    offset = address - 0xb0000000
    data = Path(header).read_bytes()
    if offset < 0x1040 or data[offset:offset + 4] != b"ACCU":
        raise ValueError("The marker selector must be in the unsigned development payload")
    control = output / "ipl3-timing-control.z64"
    control.write_bytes(data[:offset] + bytes(4) + data[offset + 4:])
    return dict(image=str(control.resolve()), sha256=digest(control.read_bytes()), offset=offset)


def patch_rdram(boot):
    fixture = Path(__file__).resolve().parents[1] / "tests" / "boot_rdram"
    shutil.copyfile(fixture / "boot_capture.inc", boot / "boot_capture.inc")
    shutil.copyfile(fixture / "packet.h", boot / "boot_rdram_packet.h")
    stage1, layout = boot / "ipl3.c", boot / "ipl3_dev.ld"
    original = {path.name: digest(path.read_bytes()) for path in (stage1, layout)}
    anchor = '__attribute__((noreturn, section(".stage1")))'
    source = replace_once(stage1.read_text(), anchor, '#include "boot_capture.inc"\n\n' + anchor)
    source = replace_once(source, "    entropy_init();",
                          """    const uint32_t entry_count = C0_COUNT();
    const uint32_t ri_in = *RI_SELECT;
    const uint32_t entry_flags = (ipl2_romType << 24) | (ipl2_tvType << 16) |
                                 (ipl2_resetType << 8);
    entropy_init();""")
    source = replace_once(source, "if (!bbplayer && *RI_SELECT == 0) {\n        memsize = rdram_init(mem_bank_init);",
                          "if (!bbplayer && ri_in == 0) {\n        memsize = rdram_init(postpone_bank_clear);")
    clear = """        // Clear memory. Skip the first 0x400"""
    before, sep, tail = source.partition(clear)
    if not sep or source.count(clear) != 1:
        raise ValueError("Expected the original Stage 1 clear block")
    end = "    debugf(\"Total memory: \", memsize);"
    _, sep, after = tail.partition(end)
    if not sep:
        raise ValueError("Missing end of the original Stage 1 clear block")
    stage1.write_text(before + """    }
    const bool capture = !bbplayer && memsize >= PROBE_MIN_RDRAM;
    if (capture)
        capture_boot_rdram(memsize, ri_in, entry_count, entry_flags);

    // Preserve the usual low boot words and keep just the snapshot out of the clear.
    rsp_bzero_init(bbplayer);
    if (capture) {
        rsp_bzero_async(0xA0000400, PROBE_BASE - 0x400);
        rsp_bzero_async(0xA0000000 + PROBE_BASE + PROBE_RESERVED,
                        memsize - TOTAL_RESERVED_SIZE - PROBE_BASE - PROBE_RESERVED);
    } else if (memsize > 0x400 + TOTAL_RESERVED_SIZE) {
        rsp_bzero_async(0xA0000400, memsize - 0x400 - TOTAL_RESERVED_SIZE);
    }

""" + end + after)
    layout.write_text(replace_once(layout.read_text(), "        __stage2_end = .;",
                                   """        __stage2_end = .;
        build/ipl3.o (.accu_rdram_capture)"""))
    return dict(sdk=SDK, source_before=original,
                source_after={path.name: digest(path.read_bytes()) for path in (stage1, layout)},
                scope="Mapped RDRAM at Stage 1 before the SDK bulk clear")


def patch_mode_current(boot):
    init = boot / "rdram.c"
    original = digest(init.read_bytes())
    # Keep the actual final calibrated write command. Readback reflects live
    # current and cannot recover the seed needed to restore the device.
    source = '#include "accu64_boot_ipl3.h"\n' + init.read_text()
    source = replace_once(source, "    int total_memory = 0;",
                          "    volatile uint32_t *const saved = (void *)ACCU_IPL3_MODE_ADDRESS;\n"
                          "    saved[0] = ACCU_IPL3_MODE_MAGIC;\n"
                          "    saved[1] = 0;\n"
                          "    int total_memory = 0;")
    source = replace_once(source, "        chip_id += 2;",
                          "        saved[2 + (chip_id >> 1)] = byteswap32(0xc6 | CCVALUE(target_cc ^ 63));\n"
                          "        saved[1] |= 1u << (chip_id >> 1);\n"
                          "        chip_id += 2;")
    init.write_text(source)
    return dict(sdk=SDK, source_before={init.name: original},
                source_after={init.name: digest(init.read_bytes())},
                scope="Cold libdragon final automatic MODE command per mapped RDRAM device")


def prepare_suite(sdk, output):
    boot = export_boot(sdk, output)
    project = Path(__file__).resolve().parents[1]
    shutil.copyfile(project / "src/boot_ipl3.h", boot / "accu64_boot_ipl3.h")
    rdram = patch_rdram(boot)
    mode = patch_mode_current(boot)
    stage, layout, loader = (boot / name for name in ("ipl3.c", "ipl3_dev.ld", "loader.c"))
    layout.write_text(replace_once(layout.read_text(), "LONG(0x3044d236);", "LONG(0x401a4800);"))
    source = '#include "accu64_boot_ipl3.h"\n' + stage.read_text()
    source = replace_once(source, '    asm ("li $sp, %0"', r'''    asm volatile (
        ".set push\n"
        ".set noreorder\n"
        "lui $k1,0xa400\n"
        "nop\n"
        "sw $k0,0x14($k1)\n"
        ".set pop\n"
        ::: "memory"
    );
    asm ("li $sp, %0"''')
    source = replace_once(source, "    C0_WRITE_COUNT(0);", """    volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;
    volatile struct accu_ipl3_mode *const mode = (void *)ACCU_IPL3_MODE_ADDRESS;
    count->magic = 0;
    mode->magic = 0;
    count->before_reset = C0_COUNT();
    C0_WRITE_COUNT(0);
    count->after_reset = C0_COUNT();""")
    source = replace_once(source, "    *PI_WR_LEN = stage2_size-1;",
                          "    count->stage2_offer = C0_COUNT();\n    *PI_WR_LEN = stage2_size-1;")
    stage.write_text(source)
    source = '#include "accu64_boot_ipl3.h"\n' + loader.read_text()
    source = replace_once(source, '    debugf("Hello from RDRAM ", __builtin_frame_address(0));',
                          "    volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;\n"
                          "    count->stage2_entry = C0_COUNT();\n"
                          "    count->magic = ACCU_IPL3_COUNT_MAGIC;\n"
                          '    debugf("Hello from RDRAM ", __builtin_frame_address(0));')
    source = replace_once(source, "*SP_RSP_ADDR = 0xA4000010;",
                          "*SP_RSP_ADDR = 0xA4000000 + ACCU_IPL3_CLEAR_FROM;")
    loader.write_text(replace_once(source, "*SP_RD_LEN = 4096-16-1;",
                                   "*SP_RD_LEN = 4096-ACCU_IPL3_CLEAR_FROM-1;"))
    return dict(sdk=SDK, rdram=rdram, mode=mode,
                source_after={path.name: digest(path.read_bytes())
                              for path in (stage, layout, loader, boot / "rdram.c")})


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
    for directory in ("src", "linker"):
        shutil.copytree(project / directory, app / directory)
    shutil.copyfile(project / "Makefile", app / "Makefile")
    (app / "tools").mkdir()
    for name in ("build_id.py", "build_test_registry.py", "rom_crc.py"):
        shutil.copyfile(project / "tools" / name, app / "tools" / name)

    src = app / "src"
    main = src / "main.c"
    main.write_text(replace_once(main.read_text(), "#define MAX_TESTS (",
                                 f"#define MAX_TESTS ({len(FIELDS) + 1} + "))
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
        "",
        "static __attribute__((noinline)) void observe_stage1(struct accu_result *result, unsigned slot)",
        "{",
        f"    if (stage1_words[0] == 0x{STAMP:08x})",
        "        accu_observe(result, stage1_words[slot]);",
        "    else",
        "        accu_skip(result, 3);",
        "}",
    ]
    rows = [f'    {{{STAMP_ID}, "boot.stage1.stamp", test_stage1_stamp}},']
    for slot, name in enumerate(FIELDS, start=1):
        header.extend([
            "",
            f"/* {FIELD_COMMENTS[name]} */",
            f"static void test_stage1_{name}(struct accu_result *result)",
            "{",
            f"    observe_stage1(result, {slot});",
            "}",
        ])
        rows.append(f'    ACCU_OBSERVATION({STAGE1_IDS[name]}, "boot.stage1.{name}", test_stage1_{name}),')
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
    for offset in (0, OFFSET):
        stamp = int.from_bytes(data[offset:offset + 4], "big")
        if stamp not in FORMATS:
            continue
        fields = FORMATS[stamp]
        size = 4 * (len(fields) + 1)
        if len(data) < offset + size:
            raise ValueError("Truncated dev-IPL3 entry snapshot")
        snapshot = data[offset:offset + size]
        words = dict(zip(fields, struct.unpack_from(f">{len(fields)}I", snapshot, 4), strict=True))
        return dict(snapshot_sha256=digest(snapshot), words=words,
                    count_span=(words["count_end"] - words["count_begin"]) & 0xffffffff)
    raise ValueError("Missing dev-IPL3 entry stamp")


def read_report(path):
    if __package__:
        from .check_text import batches
    else:
        from check_text import batches

    def observations(rows, ids, prefix):
        values = {}
        for field, test_id in ids.items():
            kind, words, name = rows[test_id]
            if kind != "OBSERVED" or name != f"boot.{prefix}.{field}":
                raise ValueError(f"Missing {prefix} observation {test_id} ({field})")
            values[field] = words[0]
        return values

    needed = {100, STAMP_ID, 108, 184, *STAGE1_IDS.values(), *ELF_IDS.values()}
    for generation, rows in batches(path.read_text()):
        if needed <= rows.keys():
            break
    else:
        raise ValueError("No single Accu64 batch contains both boot snapshots")
    for test_id, stamp, prefix in ((100, 0x41434254, "entry"), (STAMP_ID, STAMP, "stage1")):
        kind, words, name = rows[test_id]
        if kind != "MATCH" or words[:2] != (stamp, stamp) or name != f"boot.{prefix}.stamp":
            raise ValueError(f"Missing valid {prefix} marker")

    stage1 = observations(rows, STAGE1_IDS, "stage1")
    elf = observations(rows, ELF_IDS, "entry")
    return dict(generation=generation, stage1=stage1, elf_entry=elf,
                count_spans={name: (words["count_end"] - words["count_begin"]) & 0xffffffff
                             for name, words in (("stage1", stage1), ("elf_entry", elf))},
                matching={name: stage1[name] == elf[name]
                          for name in ("vi_control", "vi_h_sync", "vi_burst", "cp0_badvaddr")},
                elf_h_sync_check=rows[184][0], elf_flags=rows[108][1][0])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    stage = actions.add_parser("prepare")
    rdram = actions.add_parser("prepare-rdram", help="Stage the standalone RDRAM probe header")
    timing = actions.add_parser("prepare-ipl3-timing", help="Stage the development IPL3 timing pair")
    count = actions.add_parser("prepare-count", help="Stage the early Count reset/retain header pair")
    current = actions.add_parser("prepare-mode-current", help="Stage the automatic MODE restoration ledger")
    suite = actions.add_parser("prepare-suite")
    for action in (stage, rdram, timing, count, current, suite):
        action.add_argument("sdk", type=Path)
        action.add_argument("output", type=Path)
        action.add_argument("--n64-inst", type=Path, help="Build the staged header with an installed SDK")
        action.add_argument("--make", default="gmake")
    stage.add_argument("--project", type=Path, help="Stage the optional Accu64 application rows")
    actions.add_parser("decode").add_argument("packet", type=Path)
    actions.add_parser("report", help="Extract both handoff snapshots from a USB transcript").add_argument(
        "transcript", type=Path)
    args = parser.parse_args()
    if args.action == "decode":
        result = decode(args.packet)
    elif args.action == "report":
        result = read_report(args.transcript)
    else:
        stage_header = {"prepare": prepare, "prepare-rdram": prepare_rdram,
                        "prepare-ipl3-timing": prepare_ipl3_timing, "prepare-count": prepare_count,
                        "prepare-mode-current": prepare_mode_current, "prepare-suite": prepare_suite}[args.action]
        result = stage_header(args.sdk, args.output)
        if args.n64_inst:
            result["build"] = build(args.output, args.n64_inst, args.make)
            if args.action == "prepare-ipl3-timing":
                result["control"] = timing_control(args.output, args.n64_inst,
                                                   result["build"]["image"])
            if args.action == "prepare-count":
                result["control"] = count_control(args.output, args.n64_inst, result["build"]["image"])
        if args.action == "prepare" and args.project:
            result["application"] = prepare_app(args.project, args.output)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
