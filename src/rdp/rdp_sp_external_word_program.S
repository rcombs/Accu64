#include "rdp_clock_epoch.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_external_word_ops,"a",@progbits
    .balign 4
    .globl swe_prefixes, swe_ports

/* The target is a guarded word at the same bank offset in both SP memories. */
swe_prefixes:
    or      $v0,$a2,$zero
    sw      $a2,0($a2)
    sw      $a2,0x1000($a2)

/* Copy the LUI to the first body slot in both the load and sham. Move
   only the independent LW, and retain its value in the caller's t2 tap. */
swe_ports:
    lui     $v1,0xa410
    lw      $t2,0x10($v1)       /* DPC_CLOCK */
    lui     $v1,0xa480
    lw      $t2,0x18($v1)       /* SI_STATUS */
    lui     $v1,0xa460
    lw      $t2,0x10($v1)       /* PI_STATUS */
    lui     $v1,0xa430
    lw      $t2,0x04($v1)       /* MI_VERSION */
    .set pop
