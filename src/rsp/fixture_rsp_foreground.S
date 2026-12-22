#include "rsp_foreground.h"

    .set noreorder
    .set mips3
    .set noat
    .section .text.accu64.after_timing.rsp_foreground_cpu,"ax",@progbits
    .balign 32
    .globl accu_rsp_foreground_cpu
    .globl accu_rsp_foreground_cpu_end
accu_rsp_foreground_cpu:
    /* a0 stamps in uncached scratch, a1 tap age, a2 release age,
       a3 workload and tap selection. No stack traffic after warming. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)

    li      $t0,ACCU_SCRATCH_BASE+FG_CODE_OFFSET
    addiu   $t1,$t0,FG_CODE_BYTES-32
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,32

    lui     $s0,0xa440
    lui     $s1,0xa404
    lui     $s2,0xa430
    li      $s3,ACCU_SCRATCH_BASE+FG_RING_OFFSET
    andi    $t0,$a3,3
    addiu   $t1,$t0,-1
    sltiu   $s4,$t1,2                  /* hot and conflicting use the same block */
    addiu   $t1,$t0,-3
    sltiu   $s5,$t1,1                  /* sparse MI workload */
    li      $s6,16
    addiu   $t1,$t0,-2
    bnez    $t1,2f
     addiu  $s7,$s1,16                 /* SP_STATUS tap */
    li      $s6,FG_RING_ALIAS
2:  andi    $t1,$a3,FG_TAP_MI
    beqz    $t1,3f
     xor    $t0,$s3,$s6
    addiu   $s7,$s2,8                  /* raw MI tap */
3:  lw      $t1,0($s3)
    lw      $t1,0($t0)                 /* prime both hot lines or the alias */

    mfc0    $t8,$9
    li      $t9,3000000
.Lwait_previous:
    mfc0    $t0,$9
    lw      $t1,16($s0)
    andi    $t1,$t1,0x3fe
    addiu   $t1,$t1,-190
    subu    $t2,$t0,$t8
    beqz    $t1,.Ledge
     move   $t3,$t0
    sltu    $t2,$t2,$t9
    bnez    $t2,.Lwait_previous
     nop
    b       .Lreturn
     li     $v0,1

.Ledge:
    mfc0    $t4,$9
    lw      $t1,16($s0)
    mfc0    $t5,$9
    andi    $t1,$t1,0x3fe
    addiu   $t1,$t1,-192
    beqz    $t1,.Lstop
     subu   $t2,$t5,$t8
    move    $t3,$t4
    sltu    $t2,$t2,$t9
    bnez    $t2,.Ledge
     nop
    b       .Lreturn
     li     $v0,1

.Lstop:
    sw      $zero,0($s0)
    sw      $zero,16($s0)
    sync
    mfc0    $t0,$9
    sw      $t3,FG_EDGE_LO($a0)
    sw      $t5,FG_EDGE_HI($a0)
    sw      $t0,FG_STOP($a0)
    sync
    addu    $t5,$t5,$a2
    li      $t6,FG_RELEASE
    move    $t7,$zero                  /* completed work blocks */
    move    $t8,$zero                  /* work checksum */
    move    $t9,$zero                  /* OR of sparse MI reads */
    move    $a2,$zero                  /* number of sparse MI reads */
.Lrelease_gate:
    mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,.Lrelease_gate
     nop
    mfc0    $v1,$9
    sw      $t6,16($s1)
    sync
    mfc0    $a3,$9

.Lwork:
    beqz    $s4,.Lcompute
     addiu  $t7,$t7,1
    .rept 2
    lw      $t0,0($s3)
    xor     $s3,$s3,$s6
    addu    $t8,$t8,$t0
    .rept 5
    nop
    .endr
    .endr
    b       .Lpoll_slot
     nop
.Lcompute:
    .rept 16
    addiu   $t8,$t8,1
    .endr
.Lpoll_slot:
    andi    $t0,$t7,31
    bnez    $t0,.Ldeadline
     nop
    beqz    $s5,.Ldeadline
     nop
    lw      $t0,8($s2)
    addiu   $a2,$a2,1
    or      $t9,$t9,$t0
.Ldeadline:
    mfc0    $t0,$9
    subu    $t1,$t0,$a3
    sltu    $t1,$t1,$a1
    bnez    $t1,.Lwork
     nop

    mfc0    $t0,$9
    lw      $t2,0($s7)
    mfc0    $t1,$9
    sw      $v1,FG_RELEASE_LO($a0)
    sw      $a3,FG_RELEASE_HI($a0)
    sw      $t0,FG_TAP_LO($a0)
    sw      $t1,FG_TAP_HI($a0)
    sw      $t2,FG_VALUE($a0)
    sw      $t7,FG_BLOCKS($a0)
    sw      $t8,FG_SUM($a0)
    sw      $a2,FG_POLLS($a0)
    sw      $t9,FG_POLL_BITS($a0)
    sync
    move    $v0,$zero
.Lreturn:
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org accu_rsp_foreground_cpu+FG_CODE_BYTES
accu_rsp_foreground_cpu_end:

    .section .text.accu64.after_timing.rsp_foreground_sp,"ax",@progbits
    .balign 8
    .globl accu_rsp_foreground_sp
    .globl accu_rsp_foreground_break
    .globl accu_rsp_foreground_sp_end
accu_rsp_foreground_sp:
    ori     $1,$zero,FG_ITERATIONS
    or      $2,$zero,$zero
1:  addiu   $1,$1,-1
    bnez    $1,1b
     addiu  $2,$2,1
    ori     $3,$zero,0x400              /* SET_SIG0, no interrupt */
    mtc0    $3,$4
    ori     $1,$zero,FG_ITERATIONS
2:  addiu   $1,$1,-1
    bnez    $1,2b
     addiu  $2,$2,1
    sw      $2,0x404($zero)
accu_rsp_foreground_break:
    break   0
    nop
accu_rsp_foreground_sp_end:
