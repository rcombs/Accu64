#include "sp_local_port_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_local_port,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_slp_cpu, accu_slp_cpu_end, accu_slp_open, accu_slp_release
    .globl accu_slp_offer, accu_slp_queue, accu_slp_tap
    .globl accu_slp_warm_limit, accu_slp_status_base
    .globl accu_slr_bank_wait, accu_slr_cpu_end, accu_slr_warm_limit
accu_slp_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $ra,72($sp)
    lw      $s0,SLP_TARGET($a0)
    lw      $s1,SLP_AGE($a0)
    lw      $s2,SLP_ORIGIN($a0)
    lw      $a3,SLP_PHASE($a0)
    lw      $s3,SLP_OFFER_REG($a0)
    lw      $s4,SLP_OFFER_WORD($a0)
    lw      $s5,SLP_NEXT_MEMORY($a0)
    lw      $s6,SLP_NEXT_DRAM($a0)
    lw      $s7,SLP_NEXT_LENGTH($a0)
    lw      $fp,SLP_CPU_TAG($a0)
    lw      $ra,SLP_OFFER_LEAD($a0)
    lw      $a0,SLP_RELEASE($a0)

    move    $t1,$a2
accu_slp_warm_limit:
    addiu   $t0,$a2,accu_slp_cpu_end-accu_slp_cpu
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop

    /* No data from the plan or stack is needed again until after the
       last stamp. Count is half-rate (VR4300 User's Manual §6.3.3). */
    sru_refresh_poll 2048
    move    $k0,$v0
    move    $k1,$t7
    addiu   $t9,$a2,.Lslide-accu_slp_cpu+20
    move    $a2,$v1
accu_slp_status_base:
    lui     $at,0xa404
.Lphase:
    accu_count_phase_jump $s2
.Lslide:
    .rept 5
    nop
    .endr
    b       accu_slp_open
     nop

    .balign 32
accu_slp_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    mfc0    $t3,$9
accu_slp_release:
    sw      $a0,16($at)
    sync
    mfc0    $t4,$9
    beqz    $ra,.Loffer_gate
     addu   $ra,$ra,$t4
2:  mfc0    $t5,$9
    nop
    subu    $t5,$t5,$ra
    bltz    $t5,2b
     nop

    /* One END or LEN write opens the competing transaction. The dry
       arm keeps the same Count reference with the write suppressed. */
.Loffer_gate:
    beqz    $s3,.Lno_offer
     mfc0   $t5,$9
accu_slp_offer:
    sw      $s4,0($s3)
    sync
.Lno_offer:
    mfc0    $t6,$9
    move    $t7,$zero
    beqz    $s7,.Ltap_wait
     move   $t8,$zero
    sw      $s5,0($at)
    sw      $s6,4($at)
    sync
    mfc0    $t7,$9
accu_slp_queue:
    sw      $s7,0($s3)
    sync
    mfc0    $t8,$9

.Ltap_wait:
    addu    $s1,$s1,$t6
2:  mfc0    $t9,$9
    nop
    subu    $v1,$t9,$s1
    bltz    $v1,2b
     nop
    move    $v0,$zero
    mfc0    $t9,$9
accu_slp_tap:
    lw      $v0,0($s0)           /* Patched to SW or NOP for the other visits. */
    xori    $v0,$v0,SLP_COOKIE
    sync
    mfc0    $s2,$9

    /* Only Cause/IP2 is read while waiting for BREAK. No local-memory
       or RI read feeds the wait. An already pending IRQ has no new
       lower endpoint. */
    move    $s4,$zero
    move    $s5,$zero
    move    $a0,$zero
    addiu   $s6,$t4,4096
3:  mfc0    $s3,$9
    mfc0    $s7,$13
    andi    $s7,$s7,0x400
    bnez    $s7,4f
     subu   $v1,$s3,$s6
    ori     $a0,$a0,2
    bltz    $v1,3b
     move   $s4,$s3
    b       5f
     nop
4:  mfc0    $s5,$9
    ori     $a0,$a0,1
5:
    sw      $k0,0($a1)
    sw      $k1,4($a1)
    sw      $a2,8($a1)
    sw      $t0,12($a1)
    sw      $t1,16($a1)
    sw      $t2,20($a1)
    sw      $t3,24($a1)
    sw      $t4,28($a1)
    sw      $t5,32($a1)
    sw      $t6,36($a1)
    sw      $t7,40($a1)
    sw      $t8,44($a1)
    sw      $t9,48($a1)
    sw      $s2,52($a1)
    sw      $v0,56($a1)
    sw      $s4,60($a1)
    sw      $s5,64($a1)
    sw      $a0,68($a1)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_slp_cpu_end:

    /* SLR1 can leave the current refresh opportunity behind before
       taking the same DPC-relative phase at the fixed opening PC. */
accu_slr_bank_wait:
    addiu   $t6,$k1,512
1:  mfc0    $t3,$9
    nop
    subu    $t3,$t3,$t6
    bltz    $t3,1b
     nop
    b       .Lphase
     lui    $at,0xa404
    .balign 32
accu_slr_cpu_end:
accu_slr_warm_limit:
    addiu   $t0,$a2,accu_slr_cpu_end-accu_slp_cpu

    .balign 4
    .globl accu_slp_rsp, accu_slp_rsp_jump, accu_slp_rsp_op, accu_slp_rsp_end
accu_slp_rsp:
    lui     $8,0                  /* Producer tag patched before release. */
    ori     $8,$8,0
    ori     $9,$zero,SLP_COOKIE
accu_slp_rsp_jump:
    j       SLP_RSP_SLOT
     nop
    .org accu_slp_rsp+(SLP_RSP_SLOT-SLP_RSP_ENTRY)
accu_slp_rsp_op:
    nop                           /* Scalar access, COP0 read, or JAL. */
    nop
    nop
    sw      $9,SLP_RSP_REPLY($zero)
    ori     $10,$zero,SLP_RSP_DONE
    sw      $10,SLP_RSP_REPLY+4($zero)
    break   0
accu_slp_rsp_end:
    .set pop
