#include "count_target_successor_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_cts_runner, accu_cts_runner_end, accu_cts_body, accu_cts_copy, accu_cts_lw
    .globl accu_cts_warm_limit, accu_cts_phase_setup, accu_cts_phase_gate, accu_cts_phase_end

    .macro cts_tags offset
    li      $t9,CTR_RUNNER+CTR_JUMP_PRE_OFF
    tag     $t9,$t0,\offset
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+4
    li      $t9,CTR_TARGET
    tag     $t9,$t0,\offset+8
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+12
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+16
    tag     $a0,$t0,\offset+20,0x05
    li      $t9,CTS_STACK
    tag     $t9,$t0,\offset+24,0x05
    .endm

accu_cts_runner:
    /* a1 is the target PC, a2 selects the conflicting fills, a3 the half. */
    li      $t9,CTR_RUNNER
accu_cts_warm_limit:
    addiu   $t1,$t9,accu_cts_runner_end-accu_cts_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    li      $t9,CTR_TARGET
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    cache   0x14,64($t9)
    li      $t9,CTS_SHAM
    andi    $t0,$a2,1
    sll     $t0,$t0,12
    subu    $t0,$t9,$t0
    cache   0x14,0($t0)
    andi    $t0,$a2,2
    sll     $t0,$t0,11
    subu    $t0,$t9,$t0
    cache   0x14,32($t0)
    li      $t9,CTR_RUNNER
    cache   0x14,0($t9)
    sync

    move    $t0,$a0
    addiu   $t1,$a0,128
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    li      $t9,CTS_STACK
    lw      $t2,0($t9)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,CTS_TAGLO($a0)
    sw      $t1,CTS_TAGHI($a0)
    cts_tags CTS_PRE_TAGS
    b       .Lcts_anchor
     nop

.Lcts_phase_setup:
accu_cts_phase_setup:
    move    $a2,$sp
    move    $t9,$a1
    li      $t3,CTS_STACK
    li      $v0,CTR_RUNNER
    addiu   $v0,$v0,.Lcts_phase-accu_cts_runner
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
.Lcts_phase:
    nop
    b       .Lcts_jump_pre
     move   $sp,$t3

    .org accu_cts_runner+CTR_JUMP_PRE_OFF
.Lcts_jump_pre:
    /* Count runs at half the CPU clock (UM §6.3.3) during the
       instruction-cache refill interlock described in §4.6.3. */
    pre_counts
    jr      $t9
     mfc0   $t3,$9

    .org accu_cts_runner+CTR_FINISH_OFF
    move    $sp,$a2
    sw      $t0,CTS_STAMPS($a0)
    sw      $t1,CTS_STAMPS+4($a0)
    sw      $t2,CTS_STAMPS+8($a0)
    sw      $t5,CTS_STAMPS+12($a0)
    sw      $t6,CTS_STAMPS+16($a0)
    sw      $t7,CTS_STAMPS+20($a0)
    sw      $t3,CTS_SLOT($a0)
    sw      $t4,CTS_IMMEDIATE($a0)
    sw      $t8,CTS_DELAYED($a0)
    sw      $a3,CTS_CROSS($a0)
    cts_tags CTS_POST_TAGS
    lw      $t0,CTS_TAGLO($a0)
    lw      $t1,CTS_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ori     $t0,$zero,1
    jr      $ra
     sw     $t0,CTS_DONE($a0)

    .org accu_cts_runner+CTS_ANCHOR_OFF
.Lcts_anchor:
    /* Anchor after all fills and tag witnesses, with refresh still enabled. */
    sru_refresh_poll
    beqz    $v1,.Lcts_timeout
     nop
    sw      $v0,CTS_EDGE_LO($a0)
    sw      $t7,CTS_EDGE_HI($a0)
    sw      $v1,CTS_ANCHOR_VALID($a0)
    addiu   $t7,$t7,CTR_ANCHOR_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop
    b       .Lcts_phase_setup
     nop
.Lcts_timeout:
    /* Keep the unanchored raw stamps for timing references with static RI. */
    b       .Lcts_phase_setup
     nop

    .balign 32,0
accu_cts_runner_end:

/* CTS2 extends the warmed image and redirects only phase setup.
   The Count gate completes at the original opening triplet and JR. */
accu_cts_phase_gate:
    move    $a2,$sp
    lw      $t5,CTS_PHASE_ORIGIN($a0)
    li      $sp,CTS_STACK
    li      $t9,CTR_RUNNER
    addiu   $t9,$t9,.Lcts_phase_nops_end-accu_cts_runner
    accu_count_phase_jump $t5
    .space  20,0
.Lcts_phase_nops_end:
    b       .Lcts_jump_pre
     move   $t9,$a1
    .balign 32,0
accu_cts_phase_end:

accu_cts_body:
    /* Select one immediate instruction at +16, +24 or +28. The successor
       stamp and closing triplet stay at the same instruction addresses. */
    .space 32,0
    mfc0    $a3,$9
    nop
    or      $t8,$t3,$zero
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .word   0x08000000 | (((CTR_RUNNER + CTR_FINISH_OFF) >> 2) & 0x03ffffff)
     nop
    .org accu_cts_body+CTS_BODY_BYTES

accu_cts_copy:
    or      $t4,$t3,$zero
accu_cts_lw:
    lw      $t4,0($sp)
    .set pop
