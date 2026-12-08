#!/usr/bin/env python3
"""Build Accu64's instrumented IPL3 from pinned libdragon sources."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile


SDK = "e356bf3f56f7afbf7e5246329562f145965cfdfc"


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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--n64-inst", type=Path, required=True)
    parser.add_argument("--make", default="gmake")
    args = parser.parse_args()
    result = prepare_suite(args.sdk, args.output)
    result["build"] = build(args.output, args.n64_inst, args.make)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
