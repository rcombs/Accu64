#include "sp_row_cadence_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_row_cadence,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl src_sampler
src_sampler:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    lw      $s1,SRC_PLAN_AGE($a1)
    lw      $s2,SRC_PLAN_ORIGIN($a1)
    lw      $s3,SRC_PLAN_PHASE($a1)
    lw      $s4,SRC_PLAN_OBSERVE($a1)
    lw      $s5,SRC_PLAN_PRIME($a1)
    move    $s6,$a2
    move    $s7,$zero

    /* Save the caller and warm the complete sampler and its private
       trace lines before taking the RI witness. */
    .irp offset,0,16,32,48,64,80,96,112
    lw      $t0,\offset($s0)
    .endr
    addiu   $t0,$a2,SRC_CODE_BYTES
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sru_refresh_poll 4096
    sw      $v0,SRC_EDGE($s0)
    sw      $t7,SRC_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addu   $s1,$s1,$t7
    lw      $t0,16($t9)
    sw      $t0,SRC_RI($s0)
    mfc0    $t0,$13
    sw      $t0,SRC_INITIAL_CAUSE($s0)

.Lalign:
    mfc0    $t0,$9
    subu    $t0,$t0,$s1
    bltz    $t0,.Lalign
     nop

    /* Open the source page after the BANK witness. Neither observer
       reads RI while SP DMA can be active. */
    lw      $t0,0($s5)
    lui     $s5,0xa404
    move    $a3,$s3
    addiu   $t9,$s6,.Lphase-src_sampler+20
    accu_count_phase_jump $s2
.Lphase:
    .space 20,0
    b       .Llaunch
     nop

    .balign 32
.Llaunch:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    ori     $a0,$zero,1
    mfc0    $t3,$9
    sw      $a0,16($s5)
    sync
    mfc0    $s1,$9
    sw      $t0,SRC_OPENING($s0)
    sw      $t1,SRC_OPENING+4($s0)
    sw      $t2,SRC_OPENING+8($s0)
    sw      $t3,SRC_RELEASE($s0)
    sw      $s1,SRC_RELEASE+4($s0)
    move    $s2,$t3
    ori     $t9,$zero,SRC_TAP_START
    addiu   $a1,$s0,SRC_TAP_TRACE

    /* Count brackets successive Cause reads. The optional cursor
       tap is the only external access in the active sampling loop.
       All trace stores hit the lines prepared before the launch. */
.Lcause:
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t3,$t1,0x400
    bnez    $t3,.Lfinish
     subu   $t3,$t2,$s1
    move    $s2,$t0
    sltiu   $t4,$t3,SRC_MAX_COUNT
    beqz    $t4,.Lreturn
     sltu   $t4,$t3,$t9
    bnez    $t4,.Lcause
     sltiu  $t4,$s7,SRC_TAPS
    beqz    $t4,.Lcause
     nop

    mfc0    $t4,$9
    beqz    $s4,2f
     move   $t5,$zero
    lw      $t5,4($s5)
2:  mfc0    $t6,$9
    sw      $t4,0($a1)
    sw      $t5,4($a1)
    sw      $t6,8($a1)
    addiu   $a1,$a1,12
    addiu   $s7,$s7,1
    b       .Lcause
     sll    $t9,$t9,1

.Lfinish:
    sw      $s2,SRC_CAUSE_EDGE($s0)
    sw      $t1,SRC_CAUSE_EDGE+4($s0)
    sw      $t2,SRC_CAUSE_EDGE+8($s0)
    li      $t0,1
    sw      $t0,SRC_COMPLETE($s0)
.Lreturn:
    sw      $s7,SRC_TAP_COUNT($s0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org src_sampler+SRC_CODE_BYTES

    .balign 16
    .globl src_rsp, src_offer, src_rsp_end
src_rsp:
    lw      $t0,SRC_IN_DRAM($zero)
    lw      $t1,SRC_IN_LOCAL($zero)
    lw      $t2,SRC_IN_LENGTH($zero)
    ori     $t3,$zero,SRC_MAX_POLLS
    move    $t4,$zero
    mtc0    $t1,$0
    mtc0    $t0,$1
src_offer:
    mtc0    $t2,$2
.Lbusy:
    mfc0    $t5,$6
    beqz    $t5,.Ldone
     addiu  $t4,$t4,1
    addiu   $t3,$t3,-1
    bnez    $t3,.Lbusy
     nop
    b       .Lbreak
     move   $t6,$zero
.Ldone:
    ori     $t6,$zero,SRC_MARKER
.Lbreak:
    sw      $t4,SRC_OUT_POLLS($zero)
    sw      $t6,SRC_OUT_DONE($zero)
    break   0
     nop
src_rsp_end:
    .set pop
