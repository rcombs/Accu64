#include "count_target_refill_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_ctr_runner, accu_ctr_runner_end, accu_ctr_jump_pre, accu_ctr_jump
    .globl accu_ctr_finish, accu_ctr_body_first, accu_ctr_body_middle, accu_ctr_hot_store
    .macro tag addr,reg,offset,op=0x04
    cache   \op,0(\addr)
    nop
    nop
    nop
    mfc0    \reg,$28
    sw      \reg,\offset($a0)
    .endm

    .macro all_tags offset
    lw      $t9,CTR_SOURCE($a0)
    tag     $a1,$t0,\offset
    tag     $t9,$t0,\offset+4
    li      $t9,CTR_TARGET
    tag     $t9,$t0,\offset+8
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+12
    tag     $a0,$t0,\offset+16,0x05
    .endm

    .macro pre_counts
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .endm

accu_ctr_runner:
    /* a0 is the live block, a1 the first enclosing stamp, a2 the
       selected preparation line and a3 the requested Count half. */
    move    $v1,$ra
    li      $t9,CTR_RUNNER
    addiu   $t1,$t9,accu_ctr_runner_end-accu_ctr_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    li      $t9,CTR_TARGET-CTR_BODY_PREFIX
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    cache   0x14,64($t9)
    cache   0x14,96($t9)
    cache   0x14,0($a2)
    /* Leave a common, disjoint RDRAM instruction fetch behind the
       warm, sham and conflict preparations. */
    li      $t9,CTR_RUNNER
    cache   0x14,0($t9)
    sync

    move    $t0,$a0
    addiu   $t1,$a0,CTR_LIVE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,CTR_TAGLO($a0)
    sw      $t1,CTR_TAGHI($a0)
    all_tags CTR_PRE_TAGS

    andi    $t0,$a3,CTR_ANCHOR_FLAG
    bnez    $t0,.Lanchor
     andi   $a3,$a3,1
.Lphase_setup:
    li      $t3,CTR_ENTRY_SENTINEL
    li      $t4,CTR_COPY_SENTINEL
    li      $v0,CTR_RUNNER
    addiu   $v0,$v0,.Lphase-accu_ctr_runner
    /* With no cache or device access between the calibration and the
       pre-stamp, skip one NOP to select the reciprocal Count half. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    subu    $t2,$t1,$t0
    addiu   $t2,$t2,-1
    andi    $t2,$t2,1
    xor     $t2,$t2,$a3
    sll     $t2,$t2,2
    addu    $t2,$t2,$v0
    nop
    jr      $t2
     nop
.Lphase:
    nop
    jr      $a1
     nop

    .org accu_ctr_runner + CTR_JUMP_PRE_OFF
accu_ctr_jump_pre:
    pre_counts
accu_ctr_jump:
    .word   0x08000000 | ((CTR_TARGET >> 2) & 0x03ffffff)
     mfc0   $t3,$9

    .org accu_ctr_runner + CTR_FINISH_OFF
accu_ctr_finish:
    sw      $t0,CTR_STAMPS($a0)
    sw      $t1,CTR_STAMPS+4($a0)
    sw      $t2,CTR_STAMPS+8($a0)
    sw      $t5,CTR_STAMPS+12($a0)
    sw      $t6,CTR_STAMPS+16($a0)
    sw      $t7,CTR_STAMPS+20($a0)
    sw      $t4,CTR_COPY($a0)
    sw      $t8,CTR_DELAYED($a0)
    lw      $t0,CTR_STORE($a0)
    sw      $t0,CTR_STORE_VALUE($a0)
    all_tags CTR_POST_TAGS
    lw      $t0,CTR_TAGLO($a0)
    lw      $t1,CTR_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    nop
    nop
    ori     $t0,$zero,1
    jr      $v1
     sw     $t0,CTR_DONE($a0)

    .org accu_ctr_runner + CTR_ANCHOR_OFF
.Lanchor:
    /* The fetch and tag preparation has finished. Hold the same
       cache state through the refresh edge and both Count halves. */
    sru_refresh_poll
    beqz    $v1,.Lanchor_timeout
     nop
    sw      $v0,CTR_EDGE_LO($a0)
    sw      $t7,CTR_EDGE_HI($a0)
    sw      $v1,CTR_ANCHOR_VALID($a0)
    move    $v1,$ra
    addiu   $t7,$t7,CTR_ANCHOR_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop
    b       .Lphase_setup
     nop
.Lanchor_timeout:
    lw      $t0,CTR_TAGLO($a0)
    lw      $t1,CTR_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    jr      $ra
     nop

    .balign 32,0
accu_ctr_runner_end:

    /* Both bodies include the same warm sequential lead-in. For the
       jump arms the leading triplet runs at CTR_JUMP_PRE_OFF instead. */
    .macro target name,gap
    .balign 32
\name:
    .org \name + CTR_BODY_PREFIX + \gap - 44
    pre_counts
    nop
    mfc0    $t3,$9
    or      $t4,$t3,$zero           /* Patched to hot SW for its paired arm. */
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    or      $t8,$t3,$zero
    .word   0x08000000 | (((CTR_RUNNER + CTR_FINISH_OFF) >> 2) & 0x03ffffff)
     nop
    .org \name + CTR_BODY_BYTES
    .endm

    target accu_ctr_body_first,0
    target accu_ctr_body_middle,CTR_MIDDLE
accu_ctr_hot_store:
    sw      $t3,CTR_STORE($a0)
    .set pop

#include "count_target_successor_program.inc"
#include "icache/posted_irefill_program.inc"
