#include "rdram_cpu_sp_pending.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.csp_cpu,"a",@progbits
    .balign 32
    .globl accu_csp_cpu, accu_csp_cpu_end, accu_csp_cpu_open, accu_csp_cpu_load
accu_csp_cpu:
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
    lw      $s0,CSP_PLAN_TARGET($a0)
    lw      $s1,CSP_PLAN_AGE($a0)
    lw      $s2,CSP_PLAN_OWNER($a0)
    lw      $s3,CSP_PLAN_PRIME($a0)
    lw      $s4,CSP_PLAN_ORIGIN($a0)
    lw      $a3,CSP_PLAN_PHASE($a0)
    lw      $s5,CSP_PLAN_PROBE($a0)
    lw      $s6,CSP_PLAN_PROBE_AGE($a0)
    lw      $k0,CSP_PLAN_ORDER($a0)
    lw      $k1,CSP_PLAN_SETTLE($a0)
    lui     $s7,0xa404
    addiu   $t9,$a2,.Lopen_gate-accu_csp_cpu+20
    addiu   $t0,$a2,accu_csp_cpu_end-accu_csp_cpu
1:
    cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop

    /* Last RDRAM access until the target LW. The Count is free-running
       (VR4300 User's Manual §6.3.3). A matching register move at the LW
       site measures the local issue-to-consume floor. */
    lw      $s3,0($s3)
    xori    $s3,$s3,CSP_CONSUME
    accu_count_phase_jump $s4
.Lopen_gate:
    .rept 5
    nop
    .endr
    b       accu_csp_cpu_open
     nop

    .balign 32
accu_csp_cpu_open:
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
     nop
    ori     $t1,$zero,CSP_OWNER_BYTES-1
    sw      $t1,8($s7)
    sync
2:
    mfc0    $t1,$9
    ori     $v0,$zero,0x002d       /* Release HALT, clear BROKE, single step and IRQ-on-break. */
    mfc0    $t2,$9
    sw      $v0,16($s7)
    sync
    mfc0    $t3,$9
    addu    $s1,$t3,$s1
    move    $t7,$zero
    move    $t8,$zero
    ori     $v0,$zero,CSP_SP_FIRST
    bne     $k0,$v0,3f
     move   $t9,$zero
    addiu   $v0,$s1,-50
.Lsp_first_wait:
    mfc0    $a2,$9
    nop
    subu    $a2,$a2,$v0
    bltz    $a2,.Lsp_first_wait
     nop
    mfc0    $t7,$9
    lw      $t9,16($s7)
    mfc0    $t8,$9
3:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s1
    bltz    $v0,3b
     nop

    /* The LW uses the same address, PC and dependent consume in the
       armed and solo load visits. The signature read uses an SP register
       in a separate visit. No CPU observation follows the LW until the
       contested interval has ended. */
    mfc0    $t4,$9
accu_csp_cpu_load:
    lw      $v1,0($s0)
    xori    $v1,$v1,CSP_CONSUME
    mfc0    $t5,$9
    ori     $v0,$zero,CSP_CPU_FIRST
    bne     $k0,$v0,4f
     addu   $v0,$t3,$k1
    mfc0    $t7,$9
    lw      $t9,16($s7)
    mfc0    $t8,$9
4:
    mfc0    $t6,$9
    nop
    subu    $t6,$t6,$v0
    bltz    $t6,4b
     nop

    /* Check both SP completion conditions before touching the page
       history. This read is beyond the last scheduled RSP tap. */
    mfc0    $a2,$9
    lw      $a3,16($s7)
    mfc0    $s0,$9
    move    $s1,$zero
    move    $s2,$zero
    move    $v0,$zero
    andi    $t6,$a3,0xd
    xori    $t6,$t6,1
    bnez    $t6,6f
     nop
    beqz    $s5,6f
     addu   $s6,$s6,$t3
5:
    mfc0    $t6,$9
    nop
    subu    $t6,$t6,$s6
    bltz    $t6,5b
     nop
    mfc0    $s1,$9
    lw      $v0,0($s5)
    xori    $v0,$v0,CSP_CONSUME
    mfc0    $s2,$9
6:
    sw      $a0,CSP_EPOCH($a1)
    sw      $t0,CSP_OWNER_LO($a1)
    sw      $t1,CSP_OWNER_HI($a1)
    sw      $t2,CSP_RELEASE_LO($a1)
    sw      $t3,CSP_RELEASE_HI($a1)
    sw      $t4,CSP_ISSUE($a1)
    sw      $t5,CSP_RETURN($a1)
    sw      $v1,CSP_VALUE($a1)
    sw      $s3,CSP_PRIME($a1)
    sw      $a2,CSP_DRAIN_LO($a1)
    sw      $s0,CSP_DRAIN_HI($a1)
    sw      $a3,CSP_DRAIN_STATUS($a1)
    sw      $s1,CSP_PROBE_LO($a1)
    sw      $s2,CSP_PROBE_HI($a1)
    sw      $v0,CSP_PROBE_VALUE($a1)
    sw      $t7,CSP_ORDER_LO($a1)
    sw      $t8,CSP_ORDER_HI($a1)
    sw      $t9,CSP_ORDER_STATUS($a1)
    sw      $at,CSP_OPEN_SECOND($a1)
    sw      $ra,CSP_OPEN_THIRD($a1)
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
accu_csp_cpu_end:

    .section .rodata.csp_rsp,"a",@progbits
    .balign 8
    .globl accu_csp_rsp, accu_csp_rsp_end, accu_csp_rsp_offer, accu_csp_rsp_tap
    .globl accu_csp_rsp_offer_gate, accu_csp_rsp_tap_gate
accu_csp_rsp:
    lw      $1,CSP_RSP_SOURCE($zero)
    lw      $2,CSP_RSP_OFFER_ENTRY($zero)
    lw      $3,CSP_RSP_TAP_ENTRY($zero)
    lw      $4,CSP_RSP_QWORD($zero)
    ori     $5,$zero,CSP_LENGTH
    ori     $6,$zero,0x0400        /* SIG0 before offer. */
    ori     $7,$zero,0x1000        /* SIG1 before tap. */
    ori     $8,$zero,0x4000        /* SIG2 after tap. */
    jr      $2
     nop
    .rept CSP_OFFER_SLOTS
    nop
    .endr
accu_csp_rsp_offer_gate:
    mtc0    $4,$0
    mtc0    $1,$1
    mtc0    $6,$4
accu_csp_rsp_offer:
    mtc0    $5,$2
    jr      $3
     nop
    .rept CSP_TAP_SLOTS
    nop
    .endr
accu_csp_rsp_tap_gate:

    /* Each visit samples only one local slot. Report all four
       observations with their literal order in this instruction train.
       No RDRAM reference is introduced by a tap. */
    mtc0    $7,$4
accu_csp_rsp_tap:
    mfc0    $9,$5
    lw      $10,CSP_RSP_OWNER+CSP_OWNER_BYTES-4($zero)
    lw      $11,CSP_RSP_FOLLOW($zero)
    mfc0    $12,$4
    mtc0    $8,$4
    sw      $9,CSP_RSP_RECORD($zero)
    sw      $10,CSP_RSP_RECORD+4($zero)
    sw      $11,CSP_RSP_RECORD+8($zero)
    sw      $12,CSP_RSP_RECORD+12($zero)
    break   0
accu_csp_rsp_end:
    .set pop
