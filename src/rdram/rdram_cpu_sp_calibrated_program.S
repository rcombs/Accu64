#include "rdram_cpu_sp_calibrated.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.csc_cpu,"a",@progbits
    .balign 32
    .globl accu_csc_cpu, accu_csc_cpu_end, accu_csc_cpu_release, accu_csc_cpu_load, accu_csc_cpu_probe
accu_csc_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    lw      $s0,CSC_TARGET($a0)
    lw      $s1,CSC_AGE($a0)
    lw      $s2,CSC_OWNER($a0)
    lw      $s3,CSC_PRIME($a0)
    lw      $s4,CSC_ORIGIN($a0)
    lw      $a3,CSC_PHASE($a0)
    lw      $s5,CSC_PROBE($a0)
    lw      $s6,CSC_PROBE_AGE($a0)
    lw      $k0,CSC_POLL($a0)
    lui     $s7,0xa404
    move    $k1,$a2
    addiu   $t0,$a2,accu_csc_cpu_end-accu_csc_cpu
1:
    cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sru_refresh_poll
    beqz    $v1,.Lexit
     nop
    sw      $v0,CSC_RI_LO($a1)
    sw      $t7,CSC_RI_HI($a1)
    lw      $t0,16($t9)
    sw      $t0,CSC_RI_VALUE($a1)
    addiu   $t7,$t7,250
.Lrefresh_wait:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t7
    bltz    $t0,.Lrefresh_wait
     nop
    addiu   $t9,$k1,.Lrunway-accu_csc_cpu+20
    /* The last CPU RDRAM read before LW is always this disjoint primer.
       Count and Cause are CPU-local (VR4300 manual §§6.3.3, 6.3.6). */
    lw      $s3,0($s3)
    xori    $s3,$s3,CSC_CONSUME
    accu_count_phase_jump $s4
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopening
     nop

    .balign 32
.Lopening:
    mfc0    $a0,$9
    nop
    nop
    mfc0    $at,$9
    nop
    nop
    nop
    nop
    mfc0    $ra,$9
    mfc0    $t0,$9
    beqz    $s2,2f
     ori    $t1,$zero,CSC_OWNER_BYTES-1
    sw      $t1,8($s7)
    b       3f
     sync
2:
    nop
    b       3f
     sync
3:
    mfc0    $t1,$9
    ori     $v0,$zero,0x002d       /* Release HALT with IRQ-on-BREAK clear. */
    mfc0    $t2,$9
accu_csc_cpu_release:
    sw      $v0,16($s7)
    sync
    mfc0    $t3,$9
    addu    $s1,$t3,$s1
4:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s1
    bltz    $v0,4b
     nop
    mfc0    $t6,$9
    mfc0    $t7,$13
    mfc0    $t4,$9
accu_csc_cpu_load:
    lw      $v1,0($s0)
    xori    $v1,$v1,CSC_CONSUME
    mfc0    $t5,$9
    mfc0    $t8,$9
    mfc0    $t9,$13
    mfc0    $k1,$9

    /* No stores or device reads while crossing the sticky Cause edge.
       Keep a one-sided receipt when the first observation is high. */
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    beqz    $k0,.Lprobe
     move   $s4,$zero
    andi    $v0,$t7,CSC_IP2
    beqz    $v0,5f
     nop
    move    $s2,$t6
    b       .Lprobe
     move   $s4,$t4
5:
    move    $s0,$t6
    andi    $v0,$t9,CSC_IP2
    beqz    $v0,6f
     move   $s1,$t4
    move    $s2,$t8
    b       .Lprobe
     move   $s4,$k1
6:
    move    $s0,$t8
    move    $s1,$k1
    beqz    $s5,.Lpoll
     addiu  $a2,$t3,CSC_LATCH_LIMIT
    addu    $a2,$t3,$s6
    addiu   $a2,$a2,-18
.Lpoll:
7:
    mfc0    $s2,$9
    mfc0    $v0,$13
    mfc0    $s4,$9
    andi    $v0,$v0,CSC_IP2
    bnez    $v0,.Lprobe
     subu   $v0,$s4,$a2
    move    $s0,$s2
    bltz    $v0,7b
     move   $s1,$s4
    move    $s2,$zero
    move    $s4,$zero

.Lprobe:
    move    $k0,$zero
    move    $a2,$zero
    beqz    $s5,.Lwrite
     move   $a3,$zero
    addu    $s6,$s6,$t3
8:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s6
    bltz    $v0,8b
     nop
    mfc0    $a2,$9
accu_csc_cpu_probe:
    lw      $k0,0($s5)
    xori    $k0,$k0,CSC_CONSUME
    mfc0    $a3,$9

.Lwrite:
    /* A marker-free visitor can finish its CPU path before the RSP
       tap. Keep all packet stores beyond the latest scheduled slot. */
    addiu   $v0,$t3,CSC_SETTLE
9:
    mfc0    $s5,$9
    nop
    subu    $s5,$s5,$v0
    bltz    $s5,9b
     nop
    sw      $a0,CSC_EPOCH($a1)
    sw      $at,CSC_EPOCH_B($a1)
    sw      $ra,CSC_EPOCH_C($a1)
    sw      $s3,CSC_PRIMED($a1)
    sw      $t0,CSC_OWNER_LO($a1)
    sw      $t1,CSC_OWNER_HI($a1)
    sw      $t2,CSC_RELEASE_LO($a1)
    sw      $t3,CSC_RELEASE_HI($a1)
    sw      $t6,CSC_PRE_LO($a1)
    sw      $t7,CSC_PRE_CAUSE($a1)
    sw      $t4,CSC_ISSUE($a1)
    sw      $t5,CSC_RETURN($a1)
    sw      $v1,CSC_VALUE($a1)
    sw      $t8,CSC_POST_LO($a1)
    sw      $t9,CSC_POST_CAUSE($a1)
    sw      $k1,CSC_POST_HI($a1)
    sw      $s0,CSC_NEG_LO($a1)
    sw      $s1,CSC_NEG_HI($a1)
    sw      $s2,CSC_POS_LO($a1)
    sw      $s4,CSC_POS_HI($a1)
    sw      $a2,CSC_PROBE_LO($a1)
    sw      $a3,CSC_PROBE_HI($a1)
    sw      $k0,CSC_PROBE_VALUE($a1)
.Lexit:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_csc_cpu_end:

    .section .rodata.csc_rsp,"a",@progbits
    .balign 8
    .globl accu_csc_rsp, accu_csc_rsp_end, accu_csc_rsp_offer, accu_csc_rsp_offer_gate
    .globl accu_csc_rsp_tap_gate, accu_csc_rsp_slots, accu_csc_rsp_taps
    .globl accu_csc_rsp_drain, accu_csc_rsp_drain_mark
accu_csc_rsp:
    lw      $1,CSC_RSP_SOURCE($zero)
    lw      $2,CSC_RSP_OFFER_ENTRY($zero)
    lw      $3,CSC_RSP_TAP_ENTRY($zero)
    ori     $4,$zero,CSC_RSP_FOLLOW
    ori     $5,$zero,7
    ori     $6,$zero,0x10          /* Set sticky SP interrupt. */
    jr      $2
     nop
    .rept CSC_OFFER_WAIT * 3
    nop
    .endr
accu_csc_rsp_offer_gate:
    mtc0    $4,$0
    mtc0    $1,$1
accu_csc_rsp_offer:
    mtc0    $5,$2
    jr      $3
     nop
    .rept CSC_TAP_WAIT * 3
    nop
    .endr
accu_csc_rsp_tap_gate:
    /* Install exactly one sample and optionally an adjacent marker.
       Patching happens with SP halted before the CPU is warmed. */
accu_csc_rsp_slots:
    .rept 5
    nop
    .endr
    sw      $9,CSC_RSP_RECORD($zero)
    break   0

accu_csc_rsp_drain:
    /* Independent retirement witness. No RDRAM operation follows LEN. */
    mfc0    $9,$6
    bnez    $9,accu_csc_rsp_drain
     nop
    lw      $9,CSC_RSP_FOLLOW($zero)
accu_csc_rsp_drain_mark:
    mtc0    $6,$4
    sw      $9,CSC_RSP_RECORD($zero)
    break   0

accu_csc_rsp_taps:
    mfc0    $9,$5
    lw      $9,CSC_RSP_TAIL($zero)
    lw      $9,CSC_RSP_FOLLOW($zero)
    mtc0    $6,$4
accu_csc_rsp_end:
    .set pop
