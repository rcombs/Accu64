#include "watch_probe.h"

    .section .text.accu_watch_program,"ax",@progbits
    .set noreorder
    .set noat

/* Arguments: watched address, store operand, progress record, masked SR.
 * Keep watched instructions and the EXL release boundary addressable. */
    .macro entry name
    .globl accu_watch_\name
    .ent accu_watch_\name
accu_watch_\name:
    .endm

    .macro site name
    .globl accu_watch_site_\name
accu_watch_site_\name:
    .endm

    .macro reached phase
    addiu $t0,$zero,\phase
    sw    $t0,WATCH_PHASE($a2)
    .endm

    entry load
    sw    $a1,0($a0)          /* R-only: this store must finish before LW. */
    sync
    reached 1
    site load
    lw    $v0,0($a0)
    sw    $v0,WATCH_READ_VALUE($a2)
    reached 2
    jr    $ra
     nop
    .end accu_watch_load

    entry store
    lw    $v0,0($a0)          /* W-only: this load must retire before SW. */
    sw    $v0,WATCH_READ_VALUE($a2)
    reached 1
    site store
    sw    $a1,0($a0)
    sync
    reached 2
    jr    $ra
     nop
    .end accu_watch_store

    entry delay
    reached 1
    site delay
    b     1f
     sw   $a1,0($a0)
1:
    sync
    reached 2
    jr    $ra
     nop
    .end accu_watch_delay

    entry deferred
    ori   $t0,$a3,2
    mtc0  $t0,$12
    nop
    nop
    nop
    reached 1
    site protected_store
    sw    $a1,0($a0)
    sync
    lw    $v0,0($a0)
    sw    $v0,WATCH_EXL_DEVICE($a2)
    mfc0  $v0,$13
    mfc0  $v1,$12
    sw    $v0,WATCH_EXL_CAUSE($a2)
    sw    $v1,WATCH_EXL_STATUS($a2)
    reached 2
    addiu $t0,$zero,3
    mtc0  $a3,$12
    site deferred
    sw    $t0,WATCH_PHASE($a2)
    nop
    nop
    jr    $ra
     nop
    .end accu_watch_deferred
