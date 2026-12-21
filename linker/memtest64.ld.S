#include "memtest64.h"

OUTPUT_ARCH("mips")
ENTRY(memtest64_entry)
SECTIONS {
    .memtest64 (DEFINED(memtest64_high) ? MEMTEST64_HIGH : MEMTEST64_LOW) : {
        memtest64_image = .;
        KEEP(*(.memtest64.entry))
        *(.text .text.*)
        *(.rodata .rodata.* .rdata .rdata.*)
        . = MEMTEST64_IMAGE_BYTES;
    }
    /* All writable state lives in the uncached stack or framebuffer. */
    .data : { *(.data .data.* .sdata .sdata.* .bss .bss.* .sbss .sbss.* COMMON) }
    /DISCARD/ : { *(.MIPS.abiflags .reginfo .pdr .gnu.attributes .eh_frame*) }
}
memtest64_stack = memtest64_image + 0x20000000 + MEMTEST64_WORK_BYTES - 64;
ASSERT(SIZEOF(.data) == 0, "Memtest64 overlay must use its private stack for state")
