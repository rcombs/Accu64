#include "rdp_fill_end_pacing_layout.h"

    .section .rodata.accu64.after_scopes.final.26.fill_end_program,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_fill_end_pacing, accu_fill_end_pacing_end, accu_fill_end_write, accu_fill_end_read

/* a0: input plan, a1: warm trace, a2: installed scratch entry.
   The three scheduled shams take the same wait path as the END stores.
   Only the selected device is polled from the first offer through DP. */
accu_fill_end_pacing:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $s8,64($sp)
    sd      $ra,72($sp)
    addiu   $t0,$a2,accu_fill_end_pacing_end-accu_fill_end_pacing
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop

    lw      $s0,FEP_PLAN_ADDRESS($a0)
    lw      $s1,FEP_PLAN_MASK($a0)
    lw      $s2,FEP_PLAN_WANTED($a0)
    lw      $t1,FEP_PLAN_LINE($a0)
    lui     $s3,0xa410
    lui     $t8,0xa440
    li      $t9,FEP_BEAM_LIMIT
    mfc0    $t0,$9
    addiu   $t7,$t1,-2
.Lprior:
    mfc0    $t3,$9
    lw      $t5,16($t8)
    andi    $t6,$t5,0x3fe
    beq     $t6,$t7,.Lbeam
     move   $t2,$t3
    subu    $t6,$t3,$t0
    sltu    $t6,$t6,$t9
    bnez    $t6,.Lprior
     nop
    b       .Lreturn
     nop
.Lbeam:
    mfc0    $t3,$9
    lw      $t5,16($t8)
    andi    $t6,$t5,0x3fe
    mfc0    $t4,$9
    beq     $t6,$t1,.Lstart
     nop
    move    $t2,$t3
    subu    $t6,$t4,$t0
    sltu    $t6,$t6,$t9
    bnez    $t6,.Lbeam
     nop
    b       .Lreturn
     nop

.Lstart:
    sw      $t2,FEP_TRACE_BEAM($a1)
    sw      $t4,FEP_TRACE_BEAM+4($a1)
    sw      $t5,FEP_TRACE_VI($a1)
    lw      $t6,FEP_PLAN_STOP($a0)
    beqz    $t6,.Lprepare
     lw     $t7,FEP_PLAN_DWELL($a0)
    mfc0    $t3,$9
    sw      $t6,0($t8)
    sync
    mfc0    $t4,$9
    sw      $t3,FEP_TRACE_STOP($a1)
    sw      $t4,FEP_TRACE_STOP+4($a1)
.Ldwell:
    mfc0    $t3,$9
    subu    $t3,$t3,$t4
    sltu    $t3,$t3,$t7
    bnez    $t3,.Ldwell
     nop
.Lprepare:
    lw      $t5,16($t8)
    lw      $t6,0($t8)
    mfc0    $s5,$9
    sw      $t5,FEP_TRACE_RUN_VI($a1)
    sw      $t6,FEP_TRACE_CONTROL($a1)
    sw      $s5,FEP_TRACE_EPOCH($a1)
    li      $t9,FEP_DRAW_LIMIT
    move    $s6,$zero
    move    $s7,$zero
    move    $s8,$zero
    move    $a2,$zero
    move    $a3,$zero
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
    ori     $s4,$zero,4

.Ltick:
    mfc0    $t3,$9
    subu    $t3,$t3,$s5
    beqz    $s4,.Lobserve
     sltu   $t6,$t3,$s6
    bnez    $t6,.Lobserve
     srl    $v0,$t0,1
    addu    $v0,$v0,$a0
    lw      $t5,FEP_PLAN_ENDS($v0)
    mfc0    $t3,$9
    bnezl   $t5,2f
accu_fill_end_write:
     sw     $t5,4($s3)
2:  sync
    mfc0    $t4,$9
    subu    $t3,$t3,$s5
    subu    $t4,$t4,$s5
    addu    $v0,$a1,$t0
    sw      $t3,FEP_TRACE_OFFERS($v0)
    sw      $t4,FEP_TRACE_OFFERS+4($v0)
    addiu   $t0,$t0,8
    addiu   $s4,$s4,-1
    addiu   $s6,$s6,FEP_STEP
.Lobserve:
    mfc0    $t3,$9
accu_fill_end_read:
    lw      $t5,0($s0)
    and     $t6,$t5,$s1
    mfc0    $t4,$9
    subu    $t3,$t3,$s5
    subu    $t4,$t4,$s5
    bne     $t6,$s2,.Lnegative
     nop
    bnez    $s8,.Lfinish_check
     nop
    move    $s8,$t4
    b       .Lfinish_check
     move   $a3,$t5
.Lnegative:
    move    $s7,$t3
    move    $a2,$t5
    move    $s8,$zero
.Lfinish_check:
    mfc0    $t7,$13
    andi    $t6,$t7,0x400
    beqzl   $t6,.Ldeadline
     move   $t1,$t4
    bnez    $t2,3f
     nop
    mfc0    $t2,$9
    subu    $t2,$t2,$s5
3:  bnez    $s4,.Ldeadline
     nop
    bnez    $s8,.Lsave
     nop
.Ldeadline:
    sltu    $t6,$t4,$t9
    bnez    $t6,.Ltick
     nop
.Lsave:
    sw      $s7,FEP_TRACE_EDGE($a1)
    sw      $s8,FEP_TRACE_EDGE+4($a1)
    sw      $a2,FEP_TRACE_RAW($a1)
    sw      $a3,FEP_TRACE_RAW+4($a1)
    sw      $t7,FEP_TRACE_CAUSE($a1)
    sw      $t1,FEP_TRACE_IRQ($a1)
    sw      $t2,FEP_TRACE_IRQ+4($a1)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_fill_end_pacing_end:
    .set pop
