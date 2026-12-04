#include "rsp_prefix.h"

/* a0 = twelve raw words, a1 = release delay in Count (0..48),
 * a2 = first status poll, or -1 for cached Cause.IP2,
 * a3 = timeout in Count. The last clear and first observed samples
 * are separate before/after brackets. */
    .section .text.accu_rsp_phase_probe,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .globl accu_rsp_phase_probe
    .ent accu_rsp_phase_probe
accu_rsp_phase_probe:
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    la      $t0,.Lphase_anchor
    la      $t1,.Lphase_finish
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bne     $t2,$zero,1b
     nop
    lui     $t0,0xa404
    ori     $t1,$zero,RSP_PREFIX_RELEASE
    la      $t7,.Lphase_release
    sll     $t8,$a1,3
    subu    $t7,$t7,$t8
    slt     $t4,$a2,$zero
    or      $s6,$zero,$zero
    or      $s7,$zero,$zero
    or      $v1,$zero,$zero
    .balign 32
.Lphase_anchor:
    mfc0    $s0,$9
    jr      $t7
     nop
    /* Enter a warmed sequence of 2 CPU clocks per requested Count. */
    .rept 96
    nop
    .endr
.Lphase_release:
    mfc0    $s1,$9
    sw      $t1,16($t0)
    sync
    mfc0    $s2,$9
    bne     $t4,$zero,.Lphase_read_cause
     addu   $a2,$a2,$s1
.Lphase_due:
    mfc0    $t9,$9
    nop
    subu    $t9,$t9,$a2
    bltz    $t9,.Lphase_due
     nop
    mfc0    $t7,$9
    lw      $t6,16($t0)
    mfc0    $t8,$9
    b       .Lphase_record
     andi   $t5,$t6,1
.Lphase_read_cause:
    mfc0    $t7,$9
    mfc0    $t6,$13
    mfc0    $t8,$9
    andi    $t5,$t6,0x400
.Lphase_record:
    bnez    $v1,.Lphase_seen_first
     nop
    or      $s3,$t7,$zero
    or      $s4,$t8,$zero
    or      $s5,$t6,$zero
    ori     $v1,$zero,1
.Lphase_seen_first:
    bnez    $t5,.Lphase_finish
     sltu   $v0,$zero,$t5
    or      $s6,$t7,$zero
    or      $s7,$t8,$zero
    subu    $t9,$t8,$s1
    sltu    $t9,$t9,$a3
    beqz    $t9,.Lphase_finish
     addiu  $a2,$t7,96
    bnez    $t4,.Lphase_read_cause
     nop
    b       .Lphase_due
     nop
.Lphase_finish:
    sw      $s0,0($a0)
    sw      $s1,4($a0)
    sw      $s2,8($a0)
    sw      $s3,12($a0)
    sw      $s4,16($a0)
    sw      $s5,20($a0)
    sw      $s6,24($a0)
    sw      $s7,28($a0)
    sw      $t7,32($a0)
    sw      $t8,36($a0)
    sw      $t6,40($a0)
    sw      $v0,44($a0)
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $s7,28($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .end accu_rsp_phase_probe
    .set pop
