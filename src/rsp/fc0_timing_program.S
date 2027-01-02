#include "rsp_fc0_timing.h"

    .set mips3
    .set noreorder
    .section .rodata.rsp_fc0_timing,"a",@progbits
    .balign 32
    .globl accu_fc0_timing, accu_fc0_timing_end

    /* a0: sample; a1: installed entry; a2: line timeout; a3: poll timeout. */
accu_fc0_timing:
    addiu   $t0,$a1,accu_fc0_timing_end-accu_fc0_timing
.Lwarm:
    cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,.Lwarm
     nop
    sync
    lui     $t0,0xa404
    lui     $t1,0xa430
    lui     $t2,0xa440
    ori     $t3,$zero,FC0_RELEASE_COMMAND

    /* Align on a fresh line and leave the run unstarted on a timeout. */
    .macro wait_line line
    mfc0    $t4,$9
    ori     $t5,$zero,\line
    nop
1:  mfc0    $t6,$9
    lw      $t7,16($t2)
    subu    $t6,$t6,$t4
    andi    $t9,$t7,0x3fe
    beq     $t9,$t5,2f
     sltu   $t6,$t6,$a2
    bnez    $t6,1b
     nop
    jr      $ra
     move   $v0,$zero
2:
    .endm
    wait_line FC0_BEAM_LINE-2
    wait_line FC0_BEAM_LINE
    move    $a1,$t7

    /* Count bounds enclose the release and each raw MI.SP read. Keep
       the entire sampling history in registers until the poll ends. */
    mfc0    $t4,$9
    sw      $t3,16($t0)
    sync
    mfc0    $t5,$9
    move    $t8,$zero
    nop
    subu    $t5,$t5,$t4
.Lpoll:
    mfc0    $t6,$9
    lw      $t7,8($t1)
    mfc0    $v1,$9
    subu    $t6,$t6,$t4
    andi    $t9,$t7,1
    bnez    $t9,.Lset
     sltu   $t9,$t6,$a3
    bnez    $t9,.Lpoll
     move   $t8,$t6
    b       .Lrecord
     move   $v1,$zero
.Lset:
    subu    $v1,$v1,$t4
.Lrecord:
    sw      $t5,FC0_RELEASE_COUNT($a0)
    sw      $t8,FC0_LAST_CLEAR($a0)
    sw      $v1,FC0_FIRST_SET($a0)
    sw      $a1,FC0_BEAM($a0)
    sw      $t7,FC0_PENDING($a0)
    jr      $ra
     ori    $v0,$zero,1
    .balign 32
accu_fc0_timing_end:
