#include "../../tests/dcache_zero_phase/layout.h"

    .set noreorder
    .section .rodata.dcache_zero_overlong_reset,"a",@progbits
    .balign 32
    .globl accu_dcache_zero_overlong_reset
/* a0: new H_START, a1: output, a2: VI wait budget, a3: VI_CONTROL. */
accu_dcache_zero_overlong_reset:
    move    $t9,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lreset_wait-1b
    addiu   $t1,$t0,.Lreset_end-.Lreset_wait
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t0,0xa440
    addiu   $t1,$zero,-4
    and     $t2,$a3,$t1
    mfc0    $t3,$9
    nop
    addu    $a2,$a2,$t3
    b       .Lreset_wait
     nop

    .balign 32
.Lreset_wait:
    mfc0    $t3,$13
    mfc0    $t4,$9
    andi    $t5,$t3,0x400
    bnez    $t5,.Lreset_clear
     subu   $t4,$t4,$a2
    bltz    $t4,.Lreset_wait
     nop
    jr      $t9
     move   $v0,$zero

.Lreset_clear:
    lw      $t3,16($t0)
    sw      $zero,36($t0)
    sw      $t2,0($t0)
    sync
    mfc0    $t4,$9
    nop
    addiu   $t5,$t4,8940
.Lreset_hold:
    mfc0    $t6,$9
    nop
    subu    $t6,$t6,$t5
    bltz    $t6,.Lreset_hold
     nop
    sw      $a0,36($t0)
    sw      $a3,0($t0)
    sync
    mfc0    $t6,$9
    lw      $t7,16($t0)
    sw      $t4,OHC_RESET_CLEAR($a1)
    sw      $t6,OHC_RESET_RESTORE($a1)
    sw      $t3,OHC_RESET_BEFORE($a1)
    sw      $t7,OHC_RESET_AFTER($a1)
    jr      $t9
     addiu  $v0,$zero,1
    .balign 32
.Lreset_end:
    .org    accu_dcache_zero_overlong_reset + OHC_RESET_BYTES, 0
