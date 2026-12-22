#include "sp_row_cursor_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_row_cursor,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl scu_cpu
scu_cpu:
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
    lw      $s1,SCU_PLAN_ORIGIN($a1)
    lw      $s2,SCU_PLAN_PHASE($a1)
    lw      $s3,SCU_PLAN_READ($a1)
    lw      $s4,SCU_PLAN_GAP($a1)
    lw      $s5,SCU_PLAN_PRIME($a1)
    lw      $s7,SCU_PLAN_AGE($a1)
    addiu   $s6,$a2,.Ltap-scu_cpu
    subu    $s6,$s6,$s4
    move    $s4,$a2

    /* Plan reads finish before warming the live lines and entire image. */
    lw      $t0,0($s0)
    lw      $t0,16($s0)
    lw      $t0,32($s0)
    lw      $t0,48($s0)
    lw      $t0,64($s0)
    addiu   $t0,$a2,SCU_CODE
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sru_refresh_poll 4096
    sw      $v0,SCU_EDGE($s0)
    sw      $t7,SCU_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addu   $s7,$s7,$t7
    lw      $t0,16($t9)
    sw      $t0,SCU_RI($s0)
    mfc0    $t0,$13
    andi    $t0,$t0,0x400
    bnez    $t0,.Lreturn
     nop
.Lalign:
    mfc0    $t0,$9
    subu    $t0,$t0,$s7
    bltz    $t0,.Lalign
     nop

    /* The same uncached read warms the first page in every arm. The
       Count triplet reconstructs the chosen phase of this opening. */
    lw      $t0,0($s5)
    lui     $s5,0xa404
    move    $a3,$s2
    addiu   $t9,$s4,.Lphase-scu_cpu+20
    accu_count_phase_jump $s1
.Lphase:
    .space  20,0
    b       .Llaunch
     nop
    .balign 32
.Llaunch:
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
    nop
    nop
    nop
    nop
    mfc0    $a2,$9
    ori     $t0,$zero,1
    mfc0    $s1,$9
    sw      $t0,16($s5)
    sync
    mfc0    $s2,$9

    /* Only this load can touch a device between release and Cause.
       The no-read arm enters the Cause loop immediately. The XOR
       makes the closing stamp wait for consumption of the LW result. */
    beqz    $s3,.Lsham
     move   $v0,$s2
    jr      $s6
     nop
    .space  4*SCU_GAP_MAX,0
.Ltap:
    mfc0    $t4,$9
    lw      $t5,0($s3)
    xori    $t5,$t5,1
    mfc0    $t6,$9
    b       .Lcause
     xori   $t5,$t5,1
.Lsham:
    move    $t4,$zero
    move    $t5,$zero
    move    $t6,$zero
.Lcause:
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t3,$t1,0x400
    bnez    $t3,.Ldone
     subu   $t3,$t2,$s2
    sltiu   $t3,$t3,1024
    bnez    $t3,.Lcause
     move   $v0,$t0
    move    $t1,$zero
.Ldone:
    sw      $s1,SCU_RELEASE($s0)
    sw      $s2,SCU_RELEASE+4($s0)
    sw      $a0,SCU_OPEN($s0)
    sw      $a1,SCU_OPEN+4($s0)
    sw      $a2,SCU_OPEN+8($s0)
    sw      $t4,SCU_TAP($s0)
    sw      $t5,SCU_TAP+4($s0)
    sw      $t6,SCU_TAP+8($s0)
    sw      $v0,SCU_IRQ($s0)
    sw      $t1,SCU_IRQ+4($s0)
    sw      $t2,SCU_IRQ+8($s0)
    /* The after-interrupt BANK witness cannot perturb DMA service. */
    beqz    $t1,.Lreturn
     lui    $t9,0xa470
    mfc0    $t7,$9
    lw      $t8,16($t9)
    mfc0    $t9,$9
    sw      $t7,SCU_POST($s0)
    sw      $t8,SCU_POST+4($s0)
    sw      $t9,SCU_POST+8($s0)
.Lreturn:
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
    .org scu_cpu+SCU_CODE

    .balign 16
    .globl scu_rsp, scu_offer, scu_break, scu_end
scu_rsp:
    lw      $t0,SCU_IN_DRAM($zero)
    lw      $t1,SCU_IN_MEM($zero)
    lw      $t2,SCU_IN_LEN($zero)
    ori     $t3,$zero,256
    move    $t4,$zero
    mtc0    $t1,$0
    mtc0    $t0,$1
scu_offer:
    mtc0    $t2,$2
.Lbusy:
    mfc0    $t5,$6
    beqz    $t5,2f
     addiu  $t4,$t4,1
    addiu   $t3,$t3,-1
    bnez    $t3,.Lbusy
     nop
2:  sw      $t4,SCU_OUT_POLLS($zero)
scu_break:
    break   0
     nop
scu_end:
    .set pop
