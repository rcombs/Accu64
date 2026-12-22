#include "rdram/sru_refresh_poll.inc"

    .section .rodata.accu64.after_timing.cross_poll,"a",@progbits
    .set noreorder
    .balign 32
    .globl accu_cross_poll
accu_cross_poll:
    move    $t8,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lpoll-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    .balign 32
.Lpoll:
    sru_refresh_poll
    beqz    $v1,.Lfail
     addiu  $t7,$t7,192
    lui     $t0,0xa410
    lui     $t1,0xa430
    move    $t2,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
.Lgate:
    mfc0    $t6,$9
    subu    $t6,$t6,$t7
    bltz    $t6,.Lgate
     nop
    /* Launch through both terminal reads uses registers only. */
    mfc0    $t7,$9
    sw      $a0,4($t0)
    sync
    lw      $a3,4($t0)
.Lsample:
    bnez    $t3,.Ldp
     mfc0   $t6,$9
    lw      $v0,8($t0)
    subu    $t6,$t6,$t7
    bnel    $v0,$a0,.Ldp
     move   $t2,$t6
    mfc0    $t3,$9
    subu    $t3,$t3,$t7
.Ldp:
    bnez    $t5,.Lcheck
     mfc0   $t6,$9
    lw      $v1,8($t1)
    subu    $t6,$t6,$t7
    andi    $t9,$v1,32
    beqzl   $t9,.Lcheck
     move   $t4,$t6
    mfc0    $t5,$9
    subu    $t5,$t5,$t7
.Lcheck:
    mfc0    $t6,$9
    subu    $t6,$t6,$t7
    sltu    $t6,$t6,$a2
    beqz    $t6,.Lstore
     nop
    beqz    $t3,.Lsample
     nop
    beqz    $t5,.Lsample
     nop
.Lstore:
    sw      $t2,0($a1)
    sw      $t3,4($a1)
    sw      $t4,8($a1)
    sw      $t5,12($a1)
    sw      $a3,16($a1)
    sw      $v0,20($a1)
    sw      $v1,24($a1)
    jr      $t8
     ori    $v0,$zero,1
.Lfail:
    jr      $t8
     move   $v0,$zero
    .balign 32
.Lend:
    .org accu_cross_poll+512
