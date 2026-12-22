#include "si_idle_read_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_idle_read,"a",@progbits
    .balign 32
    .globl accu_si_idle_read, accu_si_idle_read_end

accu_si_idle_read:
    /* a0: trace, a1: target, a2: predecessor address or zero,
       a3: quiet Count after the last SI status sample, and the
       inter-load gap in its upper half. */
    daddiu  $sp,$sp,-32
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    srl     $v0,$a3,16
    andi    $a3,$a3,0xffff
    li      $t0,SIL_RUNNER
    addiu   $t1,$t0,accu_si_idle_read_end-accu_si_idle_read
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $t8,0xa480
    lui     $t9,0xa430
    mfc0    $s0,$9
    lw      $s1,24($t8)
    lw      $s2,8($t9)
    mfc0    $s3,$9
    andi    $t1,$s1,0x1003  /* SI interrupt, IO_BUSY, DMA_BUSY. */
    andi    $t2,$s2,2       /* Raw MI.SI. */
    or      $t1,$t1,$t2
    bnez    $t1,.Lreturn
     nop

    /* Count runs at half PClock even while the CPU stalls (§6.3.3).
       The last SI access is before this quiet interval. */
    mfc0    $t0,$9
2:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    sltu    $t1,$t1,$a3
    bnez    $t1,2b
     nop
    beqz    $a2,.Lsham
     nop
    mfc0    $t2,$9
    lw      $t3,0($a2)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    beqz    $v0,.Ltarget
     nop
    b       .Lrecovery
     nop

.Lsham:
    mfc0    $t2,$9
    or      $t3,$zero,$zero
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    b       .Ltarget
     nop

    .org accu_si_idle_read+SIL_TARGET_OFF
.Ltarget:
    /* The access and dependent use share one PC in every arm.
       Observe status and raw MI only after the return stamp. */
    mfc0    $t5,$9
    lw      $t6,0($a1)
    or      $t6,$t6,$zero
    mfc0    $t7,$9
    lw      $v0,24($t8)
    lw      $v1,8($t9)
    mfc0    $a3,$9
    sw      $t0,SIL_QUIET_START($a0)
    sw      $t2,SIL_PRIOR_LO($a0)
    sw      $t4,SIL_PRIOR_HI($a0)
    sw      $t3,SIL_PRIOR_VALUE($a0)
    sw      $t5,SIL_READ_LO($a0)
    sw      $t7,SIL_READ_HI($a0)
    sw      $t6,SIL_READ_VALUE($a0)
    sw      $v0,SIL_POST_STATUS($a0)
    sw      $v1,SIL_POST_MI($a0)
    sw      $a3,SIL_POST_HI($a0)
.Lreturn:
    sw      $s0,SIL_PRE_LO($a0)
    sw      $s3,SIL_PRE_HI($a0)
    sw      $s1,SIL_PRE_STATUS($a0)
    sw      $s2,SIL_PRE_MI($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    jr      $ra
     daddiu $sp,$sp,32

.Lrecovery:
    mfc0    $t1,$9
    subu    $t1,$t1,$t4
    sltu    $t1,$t1,$v0
    bnez    $t1,.Lrecovery
     nop
    b       .Ltarget
     nop
    .balign 32
accu_si_idle_read_end:
    .set pop
