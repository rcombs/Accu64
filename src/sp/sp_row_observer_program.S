#include "sp_row_observer_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_row_observer_image,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_soc_cpu, accu_soc_tap, accu_soc_cause, accu_soc_release, accu_soc_sham
    .globl accu_soc_wait, accu_soc_return
accu_soc_cpu:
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
    lw      $s2,SOC_PLAN_PHASE($a1)
    lw      $s3,SOC_PLAN_OFFSET($a1)
    lw      $s4,SOC_PLAN_REG($a1)
    lw      $s5,SOC_PLAN_PRIME($a1)
    move    $s6,$a2
    move    $s7,$zero

    /* Warm all recorder lines after the caller's final reads and stores.
       No stack or caller memory access belongs to the live aperture. */
    addiu   $t1,$s0,SOC_WORK_BYTES
    move    $t0,$s0
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    addiu   $t1,$s6,SOC_CODE_BYTES
    move    $t0,$s6
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* The raw-phase gate includes Count modulo three. Clear the rollover
       neighborhood before taking the BANK witness so the absolute Count
       residue stays continuous through the bounded sampler. */
    lui     $t9,0xfffc
6:  mfc0    $t0,$9
    sltu    $t0,$t0,$t9
    beqz    $t0,6b
     nop
    sru_refresh_poll 4096
    sw      $v0,SOC_EDGE($s0)
    sw      $t7,SOC_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addiu  $t8,$t7,SOC_AGE
    lw      $t0,16($t9)
    sw      $t0,SOC_RI($s0)
    mfc0    $t0,$13
    sw      $t0,SOC_INITIAL($s0)
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,3b
     nop
    /* The last off-chip CPU data load before release opens the source
       page. The later recorder writes only its prewarmed cache lines. */
    lw      $t0,0($s5)
    sw      $t0,SOC_PRIME($s0)
    lui     $s5,0xa404
    move    $a3,$s2
    addiu   $t9,$s6,.Lphase-accu_soc_cpu+20
    accu_count_phase_jump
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
accu_soc_release:
    sw      $a0,16($s5)
    sync
    mfc0    $t4,$9
    sw      $t0,SOC_OPENING($s0)
    sw      $t1,SOC_OPENING+4($s0)
    sw      $t2,SOC_OPENING+8($s0)
    sw      $t3,SOC_RELEASE($s0)
    sw      $t4,SOC_RELEASE+4($s0)
accu_soc_wait:
    addiu   $s1,$t3,SOC_FIRST
    addiu   $s6,$s0,SOC_TRACE

    /* VR4300 User's Manual §§6.3.3 and 6.3.6. Count measures the
       interval and Cause.IP2 gives the pending interrupt with IE clear.
       Every optional read returns to the same absolute Cause schedule. */
.Lslot:
    addu    $t7,$s1,$s3
4:  mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,4b
     nop
    mfc0    $t0,$9
accu_soc_tap:
    lw      $t1,0($s4)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    addiu   $t7,$s1,SOC_CAUSE_OFFSET
5:  mfc0    $t8,$9
    subu    $t8,$t8,$t7
    bltz    $t8,5b
     nop
    mfc0    $t4,$9
accu_soc_cause:
    mfc0    $t5,$13
    nop
    mfc0    $t6,$9
    sw      $t0,0($s6)
    sw      $t1,4($s6)
    sw      $t2,8($s6)
    sw      $t4,12($s6)
    sw      $t5,16($s6)
    sw      $t6,20($s6)
    addiu   $s7,$s7,1
    andi    $t5,$t5,0x400
    bnez    $t5,.Lfinish
     addiu  $s6,$s6,SOC_SLOT_BYTES
    sltiu   $t8,$s7,SOC_SLOTS
    bnez    $t8,.Lslot
     addiu  $s1,$s1,SOC_PERIOD
    b       .Lreturn
     nop

.Lfinish:
    /* BREAK follows BUSY clear in the resident worker. Take the closing
       RI witness before copying the cached trace into the report. */
    lui     $t9,0xa470
    lw      $t0,16($t9)
    sw      $t0,SOC_RI_CLOSE($s0)

.Lreturn:
accu_soc_return:
    sw      $s7,SOC_COUNT($s0)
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
    .org accu_soc_cpu+SOC_CODE_BYTES

accu_soc_sham:
    or      $t1,$zero,$zero

    .balign 16
    .globl accu_fwr_wait, accu_fwr_cause, accu_fwr_wait_end
accu_fwr_wait:
    move    $s3,$t3
    move    $s4,$zero
    move    $s5,$t4
    /* VR4300 User's Manual §§6.3.3 and 6.3.6. This replaces only
       the post-release SOC1 sampler. Count and Cause stay in registers
       through the IRQ. The RSP can BREAK while its DMA is still active. */
.Lfwr_poll:
    mfc0    $t0,$9
accu_fwr_cause:
    mfc0    $t1,$13
    nop
    mfc0    $t2,$9
    andi    $t5,$t1,0x400
    bnez    $t5,.Lfwr_save
     subu   $t5,$t2,$t3
    move    $s3,$t0
    move    $s4,$t1
    move    $s5,$t2
    sltiu   $t5,$t5,1800
    bnez    $t5,.Lfwr_poll
     addiu  $s7,$s7,1
.Lfwr_save:
    sw      $s3,SOC_TRACE+12($s0)
    sw      $s4,SOC_TRACE+16($s0)
    sw      $s5,SOC_TRACE+20($s0)
    sw      $t0,SOC_TRACE+36($s0)
    sw      $t1,SOC_TRACE+40($s0)
    sw      $t2,SOC_TRACE+44($s0)
    addiu   $t9,$s6,accu_soc_return-accu_soc_cpu
    jr      $t9
     nop
accu_fwr_wait_end:

    .balign 16
    .globl accu_soc_rsp, accu_soc_rsp_end, accu_soc_offer, accu_soc_poll, accu_soc_loop
accu_soc_rsp:
    lw      $t0,SOC_IN_DRAM($zero)
    lw      $t1,SOC_IN_LOCAL($zero)
    lw      $t2,SOC_IN_LENGTH($zero)
    ori     $t3,$zero,SOC_MAX_POLLS
    move    $t4,$zero
    mtc0    $t1,$0
    mtc0    $t0,$1
accu_soc_offer:
    mtc0    $t2,$2
    /* Both workers take these slots before their first BUSY read.
       Only the loop-back target changes, keeping the MFC0 PC fixed. */
    .rept SOC_PAD_SLOTS
    nop
    .endr
accu_soc_poll:
    mfc0    $t5,$6
    beqz    $t5,.Ldone
     addiu  $t4,$t4,1
    addiu   $t3,$t3,-1
accu_soc_loop:
    bnez    $t3,accu_soc_poll
     nop
    b       .Lbreak
     move   $t6,$zero
.Ldone:
    ori     $t6,$zero,SOC_DONE
.Lbreak:
    sw      $t4,SOC_OUT_POLLS($zero)
    sw      $t6,SOC_OUT_DONE($zero)
    break   0
     nop
accu_soc_rsp_end:
    .set pop
