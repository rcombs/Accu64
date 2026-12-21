#include "../memtest64.h"

.set noreorder
.section .memtest64.entry, "ax", @progbits
.balign 32
.word MEMTEST64_MAGIC
.space MEMTEST64_ENTRY - 4
.globl memtest64_entry
.ent memtest64_entry
memtest64_entry:
    /* Flush the boot/previous image's dirty data before the new stack or
       any destructive sweep. Keep the incoming state pointer in a0. */
    lui     $t0, 0x8000
    addiu   $t1, $t0, 0x2000
1:
    cache   0x01, 0($t0)  /* Index Writeback Invalidate D */
    addiu   $t0, $t0, 16
    bne     $t0, $t1, 1b
     nop
    sync
    lui     $sp, %hi(memtest64_stack)
    j       memtest64_run
     addiu  $sp, $sp, %lo(memtest64_stack)
.end memtest64_entry
