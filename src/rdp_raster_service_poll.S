#include "rdp_raster_service.h"
#include "rdp_raster_right_edge_layout.h"

    .set noreorder
    .set noat
    .set mips3
#if defined(ACCU_NO_Z_FREEZE)
#include "rdp_no_z_freeze_layout.h"
#define POLL_ENTRY accu_no_z_freeze_poll
#define POLL_BYTES RIGHT_EDGE_CODE_BYTES
    .section .text.accu64.after_scopes.final.115.no_z_freeze_poll,"ax",@progbits
#elif defined(ACCU_NO_Z_CREDIT)
#include "rdp_no_z_credit_layout.h"
#define POLL_ENTRY accu_no_z_credit_poll
#define POLL_BYTES RIGHT_EDGE_CODE_BYTES
    .section .text.accu64.after_scopes.final.108.no_z_credit_poll,"ax",@progbits
#elif defined(ACCU_LOADBLOCK_HORIZONTAL)
#include "rdp_loadblock_live_beam_layout.h"
#include "rdp_loadblock_horizontal_layout.h"
#define POLL_ENTRY accu_loadblock_horizontal_poll
#define POLL_BYTES LB_BEAM_CODE_BYTES
    .section .text.accu64.after_scopes.final.55.loadblock_horizontal_poll,"ax",@progbits
#elif defined(ACCU_LOADBLOCK_INTAKE)
#include "rdp_loadblock_live_beam_layout.h"
#include "rdp_loadblock_intake_layout.h"
#define POLL_ENTRY accu_loadblock_intake_poll
#define POLL_BYTES LB_BEAM_CODE_BYTES
    .section .text.accu64.after_scopes.final.55.loadblock_intake_poll,"ax",@progbits
#elif defined(ACCU_LOADBLOCK_LIVE_BEAM)
#include "rdp_loadblock_live_beam_layout.h"
#define POLL_ENTRY accu_loadblock_live_poll
#define POLL_BYTES LB_BEAM_CODE_BYTES
    .section .text.accu64.after_scopes.final.54.loadblock_live_poll,"ax",@progbits
#elif defined(ACCU_RASTER_RIGHT_EDGE)
#define POLL_ENTRY accu_raster_right_edge_poll
#define POLL_BYTES RIGHT_EDGE_CODE_BYTES
    .section .text.accu64.after_scopes.final.9.raster_right_edge_poll,"ax",@progbits
#elif defined(ACCU_RASTER_FOOTPRINT)
#define POLL_ENTRY accu_raster_footprint_poll
#define POLL_BYTES FOOTPRINT_CODE_BYTES
#define POLL_LIMIT FOOTPRINT_LIMIT
    .section .text.accu64.after_scopes.final.3.raster_footprint_poll,"ax",@progbits
#else
#define POLL_ENTRY accu_raster_service_poll
#define POLL_BYTES RASTER_CODE_BYTES
#define POLL_LIMIT RASTER_LIMIT
    .section .text.accu64.after_timing.raster_service_poll,"ax",@progbits
#endif
    .balign 32
    .globl POLL_ENTRY
    .ent POLL_ENTRY
POLL_ENTRY:
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    addiu   $sp,$sp,-64
    sd      $s6,48($sp)
    sd      $s7,56($sp)
#else
    addiu   $sp,$sp,-48
#endif
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    li      $t0,RASTER_CODE
    addiu   $t1,$t0,POLL_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    lw      $s0,RASTER_START($a0)
    lw      $s1,RASTER_END($a0)
    lui     $s2,0xa440
    lui     $s3,0xa410
    lui     $s4,0xa430
    li      $s5,2200000
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    lw      $v1,LB_HORIZONTAL_AGE($a0)
    lw      $a3,LB_HORIZONTAL_EARLY_LINE($a0)
    lw      $v0,LB_HORIZONTAL_LATE_LINE($a0)
    lw      $t7,RIGHT_EDGE_OBSERVER($a0)
#endif
#ifdef ACCU_LOADBLOCK_LIVE_BEAM
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    move    $t0,$a3
#else
    addiu   $t0,$zero,LB_BEAM_EARLY_LINE
#endif
    sw      $t0,12($s2)
    sw      $zero,16($s2)
    sync

    /* Latch the beam once, then anchor the measured offer to the later
       interrupt. Neither polling loop reads VI_CURRENT. */
    .macro beam_compare opening, closing, pending, retain=0
    mfc0    $t8,$9
    move    $t9,$t8
1:  mfc0    $t1,$9
    lw      $t2,8($s4)
    mfc0    $t3,$9
    andi    $t4,$t2,8
    bnez    $t4,2f
     subu   $t4,$t3,$t8
    sltu    $t4,$t4,$s5
    bnez    $t4,1b
     move   $t9,$t1
    .if \retain
    /* Retire a prepared START with an empty range on compare timeout. */
    sw      $s0,4($s3)
    sync
    .endif
    b       .Lreturn
     nop
2:
    .if \retain
    move    $s6,$t9
    move    $s7,$t3
    move    $s0,$t2
    .else
    sw      $t9,\opening($a0)
    sw      $t3,\closing($a0)
    sw      $t2,\pending($a0)
    .endif
    .endm

    beam_compare LB_BEAM_EARLY_LO,LB_BEAM_EARLY_HI,LB_BEAM_EARLY_MI
    mfc0    $t1,$9
    .globl accu_loadblock_live_vi_read
accu_loadblock_live_vi_read:
    lw      $t2,16($s2)
    mfc0    $t3,$9
    sw      $t1,LB_BEAM_READ_LO($a0)
    sw      $t3,LB_BEAM_READ_HI($a0)
    sw      $t2,LB_BEAM_READ_VALUE($a0)
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    move    $t0,$v0
#else
    addiu   $t0,$zero,RASTER_PHASE
#endif
    sw      $t0,12($s2)
    sw      $zero,16($s2)
    sync

#ifdef ACCU_LOADBLOCK_HORIZONTAL
    /* Stage START before the final anchor. Keep the compare stamps in
       registers through the END deadline and the selected observation. */
    sw      $s0,0($s3)
    sync
    beam_compare RASTER_EDGE_LO,RASTER_EDGE_HI,LB_BEAM_LATE_MI,1
#else
    beam_compare RASTER_EDGE_LO,RASTER_EDGE_HI,LB_BEAM_LATE_MI
#endif
#else
    mfc0    $t8,$9
    lw      $t0,16($s2)
    move    $t9,$t8
.Ledge:
    mfc0    $t1,$9
    lw      $t2,16($s2)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
#ifdef ACCU_RASTER_FOOTPRINT
    .globl accu_footprint_previous_line
accu_footprint_previous_line:
#elif defined(ACCU_RASTER_RIGHT_EDGE)
    .globl accu_right_edge_previous_line
accu_right_edge_previous_line:
#endif
    xori    $t4,$t4,RASTER_PHASE-2
    andi    $t5,$t2,0x3fe
#ifdef ACCU_RASTER_FOOTPRINT
    .globl accu_footprint_target_line
accu_footprint_target_line:
#elif defined(ACCU_RASTER_RIGHT_EDGE)
    .globl accu_right_edge_target_line
accu_right_edge_target_line:
#endif
    xori    $t5,$t5,RASTER_PHASE
    or      $t4,$t4,$t5
    beqz    $t4,.Laligned
     subu   $t4,$t3,$t8
    move    $t0,$t2
    sltu    $t4,$t4,$s5
    bnez    $t4,.Ledge
     move   $t9,$t1
    b       .Lreturn
     nop
.Laligned:
    sw      $t0,RASTER_PREVIOUS($a0)
    sw      $t2,RASTER_LINE($a0)
    sw      $t9,RASTER_EDGE_LO($a0)
    sw      $t3,RASTER_EDGE_HI($a0)
#endif
#ifdef ACCU_NO_Z_CREDIT
    lw      $v1,NCC_ADDRESS($a0)
    lw      $v0,NCC_AGE($a0)
    lw      $t5,NCC_TARGET($a0)
    lw      $t6,NCC_MASK($a0)
#elif defined(ACCU_NO_Z_FREEZE)
    lw      $v1,NZF_ADDRESS($a0)
    lw      $v0,NZF_AGE($a0)
    lw      $t5,NZF_OBSERVER($a0)
    lw      $t6,NZF_SET_WORD($a0)
#endif
#if defined(ACCU_RASTER_RIGHT_EDGE) && !defined(ACCU_LOADBLOCK_INTAKE) && !defined(ACCU_LOADBLOCK_LIVE_BEAM)
    .globl accu_right_edge_launch_age
accu_right_edge_launch_age:
#endif
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    /* VR4300 User's Manual §6.3.3. Count is free-running and wraps. */
    addu    $t0,$t3,$v1
#else
    addiu   $t0,$t3,RASTER_AGE
#endif
.Llaunch:
    mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,.Llaunch
     nop
#ifdef ACCU_LOADBLOCK_LIVE_BEAM
    move    $a3,$zero             /* There is no VI_CURRENT sample here. */
#else
    lw      $a3,16($s2)
#endif
#ifndef ACCU_LOADBLOCK_HORIZONTAL
    sw      $s0,0($s3)
    sync
#endif
    mfc0    $a1,$9
    sw      $s1,4($s3)
    sync
    mfc0    $a2,$9

#if defined(ACCU_NO_Z_FREEZE)
#include "rdp_no_z_freeze_observe.inc"
#elif defined(ACCU_NO_Z_CREDIT)
    /* One address, one read PC. A mask of zero finishes after the first
       sample. Deadline visits hold the last negative sample in registers. */
    addu    $t0,$a2,$v0
    move    $t7,$a1
    move    $t8,$zero
    move    $v0,$zero
    li      $s5,NCC_LIMIT
    nop
    .balign 32
.Lcredit_wait:
    mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,.Lcredit_wait
     nop
    mfc0    $t1,$9
    lw      $t2,0($v1)
    mfc0    $t3,$9
    and     $t4,$t2,$t6
    sltu    $t4,$t4,$t5
    addiu   $v0,$v0,1
    beqz    $t4,.Lcredit_done
     nop
    addiu   $t0,$t0,NCC_STEP
    subu    $t9,$t0,$a2
    sltu    $t9,$t9,$s5
    beqz    $t9,.Lcredit_done
     nop
    move    $t7,$t1
    b       .Lcredit_wait
     move   $t8,$t2
.Lcredit_done:
    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)
    sw      $a3,RASTER_BEAM($a0)
    sw      $t1,RASTER_CURSOR_LO($a0)
    sw      $t3,RASTER_CURSOR_HI($a0)
    sw      $t7,RASTER_IRQ_LO($a0)
    sw      $t2,RASTER_CURRENT($a0)
    sw      $v0,RASTER_POLLS($a0)
    sw      $t8,RASTER_LAST_ACTIVE($a0)
#elif defined(ACCU_RASTER_RIGHT_EDGE)
#ifdef ACCU_LOADBLOCK_INTAKE
#include "rdp_loadblock_intake_observe.inc"
#endif
#include "rdp_raster_right_edge_observe.inc"
#else
    /* Offsets in Count from the observed END write. Use separate
       cursor and MI bounds even when both change at one aperture. */
    addiu   $t0,$a2,RASTER_STEP
    move    $t5,$zero                  /* Last nonterminal lower bound */
    move    $t6,$zero                  /* First terminal upper bound */
    move    $t7,$zero                  /* Last clear MI lower bound */
    move    $t8,$zero                  /* Last active CURRENT word */
    move    $s0,$zero                  /* First asserted MI upper bound */
    move    $s2,$zero                  /* Raw MI word at first assertion */
    move    $v0,$zero
    li      $s5,POLL_LIMIT
.Lpoll_wait:
    mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,.Lpoll_wait
     nop
    mfc0    $t1,$9
    lw      $t2,8($s3)
    mfc0    $t3,$9
    lw      $t4,8($s4)
    mfc0    $t9,$9
    addiu   $v0,$v0,1
#ifdef ACCU_RASTER_FOOTPRINT
    /* Copy two existing poll observations after both reads have closed. */
    .globl accu_footprint_first_cut, accu_footprint_second_cut_branch, accu_footprint_last_cut_guard
accu_footprint_first_cut:
    xori    $v1,$v0,FOOTPRINT_CUT_1_POLL
accu_footprint_second_cut_branch:
    beqz    $v1,.Lcut1
     xori   $v1,$v0,FOOTPRINT_CUT_2_POLL
    bnez    $v1,.Lsampled
     nop
    sw      $t1,FOOTPRINT_CUT2+0($a0)
    sw      $t3,FOOTPRINT_CUT2+4($a0)
    sw      $t2,FOOTPRINT_CUT2+8($a0)
    sw      $t4,FOOTPRINT_CUT2+12($a0)
    b       .Lsampled
     sw     $t9,FOOTPRINT_CUT2+16($a0)
.Lcut1:
    sw      $t1,FOOTPRINT_CUT1+0($a0)
    sw      $t3,FOOTPRINT_CUT1+4($a0)
    sw      $t2,FOOTPRINT_CUT1+8($a0)
    sw      $t4,FOOTPRINT_CUT1+12($a0)
    sw      $t9,FOOTPRINT_CUT1+16($a0)
.Lsampled:
#endif
    bnez    $t6,.Lirq
     nop
    beql    $t2,$s1,.Lirq
     move   $t6,$t3
    move    $t5,$t1
    move    $t8,$t2
.Lirq:
    bnez    $s0,.Lnext
     andi   $v1,$t4,0x20
    bnez    $v1,.Lseen
     nop
    b       .Lnext
     move   $t7,$t3
.Lseen:
    move    $s0,$t9
    move    $s2,$t4
.Lnext:
    beqz    $t6,.Ladvance
     nop
#ifdef ACCU_RASTER_FOOTPRINT
accu_footprint_last_cut_guard:
    sltiu   $v1,$v0,FOOTPRINT_CUT_2_POLL
    bnez    $v1,.Ladvance
     nop
#endif
    bnez    $s0,.Ldone
     nop
.Ladvance:
    addiu   $t0,$t0,RASTER_STEP
    subu    $t9,$t0,$a2
    sltu    $t9,$t9,$s5
    bnez    $t9,.Lpoll_wait
     nop
.Ldone:
    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)
    sw      $a3,RASTER_BEAM($a0)
    sw      $t5,RASTER_CURSOR_LO($a0)
    sw      $t6,RASTER_CURSOR_HI($a0)
    sw      $t7,RASTER_IRQ_LO($a0)
    sw      $s0,RASTER_IRQ_HI($a0)
    sw      $t2,RASTER_CURRENT($a0)
    sw      $s2,RASTER_MI($a0)
    sw      $v0,RASTER_POLLS($a0)
    sw      $t8,RASTER_LAST_ACTIVE($a0)
#endif
.Lreturn:
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    ld      $s6,48($sp)
    ld      $s7,56($sp)
#endif
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
#ifdef ACCU_LOADBLOCK_HORIZONTAL
     addiu  $sp,$sp,64
#else
     addiu  $sp,$sp,48
#endif
    .org POLL_ENTRY + POLL_BYTES
    .end POLL_ENTRY
