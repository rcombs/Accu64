#include "pi_staging_layout.h"
#include "pi_raw_irq.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_pi_stage_code, accu_pi_stage_end, accu_pi_stage_issue, accu_pi_stage_raw, accu_pi_stage_tap
accu_pi_stage_code:
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    move  $s0,$a0
    move  $t0,$a1
    addiu $t1,$a1,accu_pi_stage_end-accu_pi_stage_code
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    lw    $t0,PIB_GATE($s0)
    lw    $t1,PIB_LENGTH($s0)
    lw    $s1,PIB_TAP_AGE($s0)
    lw    $s2,PIB_TAP_ADDR($s0)
    lui   $t3,0xa460
    lui   $a0,0xa430
    addiu $a0,$a0,8
2:  mfc0  $t2,$9
    subu  $t2,$t2,$t0
    bltz  $t2,2b
     nop
    mfc0  $s3,$9
    mfc0  $s4,$9
    mfc0  $s5,$9
accu_pi_stage_issue:
    sw    $t1,12($t3)
    sync
    mfc0  $s6,$9
    lw    $s7,16($t3)
    move  $a1,$s5
    beqz  $s2,accu_pi_stage_raw
     addiu $a2,$s5,PIB_LIMIT-1

    /* Keep the raw IRQ loop separate from this one-shot KSEG1 sample.
       If MI has asserted at the tap, keep the corresponding wider cut. */
    addu  $s1,$s1,$s6
3:  mfc0  $t0,$9
    subu  $t1,$t0,$s1
    bltz  $t1,3b
     nop
    mfc0  $t0,$9
    lw    $t1,0($a0)
    mfc0  $t2,$9
accu_pi_stage_tap:
    lw    $t3,0($s2)
    xor   $t3,$t3,$zero
    mfc0  $t4,$9
    lw    $t5,0($a0)
    mfc0  $t6,$9
    sw    $t0,PIB_TAP($s0)
    sw    $t1,PIB_TAP+4($s0)
    sw    $t2,PIB_TAP+8($s0)
    sw    $t3,PIB_TAP+12($s0)
    sw    $t4,PIB_TAP+16($s0)
    sw    $t5,PIB_TAP+20($s0)
    sw    $t6,PIB_TAP+24($s0)
    andi  $t7,$t1,0x10
    bnez  $t7,5f
     move $v0,$t1
    andi  $t7,$t5,0x10
    bnez  $t7,4f
     move $a1,$t0
    b     accu_pi_stage_raw
     move $a1,$t4
4:  move  $v0,$t5
    b     5f
     move $t2,$t6

    .balign 32
    pi_raw_poll accu_pi_stage_raw
5:  sw    $s3,PIB_PHASE($s0)
    sw    $s4,PIB_PHASE+4($s0)
    sw    $s5,PIB_PHASE+8($s0)
    sw    $s6,PIB_ISSUE_HI($s0)
    sw    $s7,PIB_BUSY($s0)
    sw    $a1,PIB_RAW($s0)
    sw    $t2,PIB_RAW+4($s0)
    sw    $v0,PIB_MI($s0)
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $ra
     addiu $sp,$sp,64
    .balign 32
accu_pi_stage_end:
