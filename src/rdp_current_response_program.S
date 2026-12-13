#include "rdp_current_response.h"

    .set push
    .set noreorder
    .set noat

    .section .rodata.dcr_cpu,"a",@progbits
    .balign 32
    .globl accu_dcr_cpu,accu_dcr_cpu_end,accu_dcr_phase,accu_dcr_load,accu_dcr_end_store
accu_dcr_cpu:
    addiu   $t0,$a2,accu_dcr_cpu_end-accu_dcr_cpu
0:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,0b
     nop
    sync
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    or      $s0,$a1,$zero
    lw      $s1,DCR_PLAN_PHASE_PC($a0)
    lw      $t9,DCR_PLAN_ADDRESS($a0)
    lw      $s7,DCR_PLAN_RSP($a0)
    lw      $t5,DCR_PLAN_END($a0)
    lw      $t6,DCR_PLAN_AGE($a0)
    lui     $t2,0xa404
    lui     $t3,0xa410
    ori     $t4,$zero,1
    or      $v0,$zero,$zero
    or      $v1,$zero,$zero
    .balign 32
    mfc0    $s2,$9
    .rept 4
    nop
    .endr
    mfc0    $s3,$9
    sw      $t4,16($t2)              /* Clear HALT. */
    sync
    mfc0    $s4,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s3
    sltiu   $t0,$t0,DCR_END_AGE
    bnez    $t0,1b
     nop
    mfc0    $s5,$9
accu_dcr_end_store:
    bnezl   $t5,2f
     sw     $t5,4($t3)              /* Mapped END. */
2:  sync
    mfc0    $s6,$9
    bnez    $s7,.Ldcr_cause
     nop

3:  mfc0    $t0,$9
    subu    $t0,$t0,$s3
    subu    $t0,$t0,$t6
    bltz    $t0,3b
     nop
    jr      $s1
     nop
accu_dcr_phase:
    .rept 5
    nop
    .endr
    .balign 32
    mfc0    $t0,$9
    .rept 4
    nop
    .endr
    mfc0    $t1,$9
    nop
accu_dcr_load:
    lw      $t2,0($t9)
    xori    $t2,$t2,0x5149
    mfc0    $t3,$9
    mfc0    $t4,$9
    b       .Ldcr_park
     nop

.Ldcr_cause:
4:  mfc0    $t1,$9
    mfc0    $t2,$13
    mfc0    $t3,$9
    andi    $t0,$t2,0x400
    bnez    $t0,5f
     nop
    subu    $t7,$t3,$s3
    sltiu   $t7,$t7,DCR_CAUSE_TIMEOUT
    or      $v0,$t1,$zero
    bnez    $t7,4b
     or     $v1,$t3,$zero
5:  or      $t0,$t1,$zero
    or      $t4,$t3,$zero
.Ldcr_park:
6:  mfc0    $t7,$9
    subu    $t7,$t7,$s3
    sltiu   $t7,$t7,DCR_PARK_AGE
    bnez    $t7,6b
     nop
    sw      $s2,DCR_RELEASE_EARLY($s0)
    sw      $s3,DCR_RELEASE_OPEN($s0)
    sw      $s4,DCR_RELEASE_CLOSE($s0)
    sw      $s5,DCR_END_OPEN($s0)
    sw      $s6,DCR_END_CLOSE($s0)
    sw      $t0,DCR_TAP_EARLY($s0)
    sw      $t1,DCR_TAP_OPEN($s0)
    sw      $t3,DCR_TAP_CLOSE($s0)
    sw      $t4,DCR_TAP_TAIL($s0)
    sw      $t2,DCR_TAP_VALUE($s0)
    sw      $v0,DCR_NEGATIVE_OPEN($s0)
    sw      $v1,DCR_NEGATIVE_CLOSE($s0)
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
    .balign 32
accu_dcr_cpu_end:
    .org accu_dcr_cpu + DCR_CODE_BYTES

    .section .rodata.dcr_rsp,"a",@progbits
    .balign 16
    .globl accu_dcr_rsp,accu_dcr_rsp_end,accu_dcr_sp_dma,accu_dcr_sp_sample,accu_dcr_sp_signal
accu_dcr_rsp:
    lw      $1,DCR_SP_INPUT($zero)
    lw      $2,DCR_SP_INPUT+4($zero)
    lw      $3,DCR_SP_INPUT+8($zero)
    ori     $8,$zero,0x10
    or      $12,$zero,$zero
    mtc0    $zero,$0
    mtc0    $1,$1
accu_dcr_sp_dma:
    mtc0    $2,$2
    jr      $3
     nop
    .rept 184
    nop
    .endr
accu_dcr_sp_sample:
    mfc0    $12,$10                  /* DPC CURRENT for RSP-observer visits. */
accu_dcr_sp_signal:
    mtc0    $8,$4
    sw      $12,DCR_SP_RESULT($zero)
    break   0                        /* INTR_BREAK is disabled. */
accu_dcr_rsp_end:
    .set pop
