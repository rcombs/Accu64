#include "refill_refresh_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .section .rodata.refill_refresh_runner,"a",@progbits
    .balign 32
    .globl accu_refill_refresh_runner
accu_refill_refresh_runner:
    /* a0: prepared plan. a1: uncached result. The copied program is hot
       before it reads its fixed prime. No code outside the copy runs
       between the preceding refresh edge and the last timed word. */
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
    move    $s8,$a1
    lw      $t4,RR_PLAN_DATA($a0)
    lw      $t5,RR_PLAN_WORK($a0)
    lw      $t8,RR_PLAN_PAUSE($a0)
    lw      $t7,RR_PLAN_AGE($a0)
    lw      $t9,RR_PLAN_ARMED($a0)
    lw      $t2,RR_PLAN_PRIME($a0)
    lw      $s2,RR_PLAN_BANK($a0)
    lw      $v1,RR_PLAN_ORIGIN($a0)
    lw      $v0,RR_PLAN_LOCK_PHASE($a0)
    cache   0x15,0($t4)
    cache   0x15,16($t4)
    cache   0x15,32($t4)
    cache   0x15,48($t4)
    sync
    lw      $t1,RR_PLAN_HOT($a0)
    beqz    $t1,.Lwarm_code
     nop
    lw      $t1,0($t4)
    lw      $t1,16($t4)
    lw      $t1,32($t4)
    lw      $t1,48($t4)
.Lwarm_code:
    addiu   $t0,$a2,.Lcritical - accu_refill_refresh_runner
    addiu   $t1,$a2,.Lcritical_end - accu_refill_refresh_runner
0:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,0b
     nop
    sync
    .balign 32
.Lcritical:
    lui     $t6,0xa470
    lw      $t2,0($t2)
    sw      $t2,RR_PRIME($s8)
    mfc0    $t0,$9
    lw      $t1,16($t6)
    move    $t3,$t0
1:  mfc0    $t2,$9
    lw      $a3,16($t6)
    mfc0    $s0,$9
    xor     $s1,$a3,$t1
    xor     $s3,$a3,$s2
    nor     $s3,$s3,$zero
    and     $s1,$s1,$s3       /* BANK changed and now matches the paired arm. */
    sll     $s1,$s1,15
    bltz    $s1,2f
     move   $t1,$a3
    subu    $s1,$s0,$t0
    sltiu   $s1,$s1,RR_EDGE_TIMEOUT
    bnez    $s1,1b
     move   $t3,$t2
    b       .Lexit
     nop
2:  sw      $t3,RR_EDGE_LO($s8)
    sw      $s0,RR_EDGE_HI($s8)
    sw      $a3,RR_EDGE_WORD($s8)
    addu    $t7,$t7,$s0
3:  mfc0    $s1,$9
    subu    $s1,$s1,$s0
    sltiu   $s1,$s1,RR_SETTLE
    bnez    $s1,3b
     nop
    lw      $a3,16($t6)
    mfc0    $t3,$9
    sw      $t3,RR_GATE_START($s8)
    beqz    $t8,4f
     lui    $t1,RR_ENABLE >> 16
    and     $t2,$a3,$t1
    beqz    $t2,.Lexit
     nop
    sw      $a3,0($t9)
    nor     $t1,$zero,$t1
    and     $t1,$a3,$t1
    sw      $t1,16($t6)
    sync
4:  addiu   $t0,$t7,-RR_PRE_LEAD
5:  mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,5b
     nop
    lw      $t2,16($t6)
    mfc0    $t3,$9
    sw      $t1,RR_PRE_LO($s8)
    sw      $t3,RR_PRE_HI($s8)
    sw      $t2,RR_PRE_WORD($s8)
    li      $t0,0x811c9dc5
    beqz    $v0,6f
     nop
    addiu   $t7,$t7,-RR_PHASE_LEAD
6:  mfc0    $t1,$9
    subu    $t2,$t1,$t7
    bltz    $t2,6b
     nop

    /* Keep the RI, data and restoration registers live across the
       register-only Count gate. Both arms use the scope's Count origin. */
    beqz    $v0,.Lbody
     nop
    move    $s2,$t4
    move    $s3,$t6
    move    $s4,$t9
    move    $s5,$a3
    move    $a3,$zero
    addiu   $t9,$a2,.Lphase_run - accu_refill_refresh_runner
    accu_count_phase_jump $v1
    .rept 5
    nop
    .endr
.Lphase_run:
    b       .Lrestore_live
     nop
.Lrestore_live:
    move    $t4,$s2
    move    $t6,$s3
    move    $t9,$s4
    move    $a3,$s5
.Lbody:
    /* Keep all first-word stamps and the signature in registers. The
       opening stamp covers the adjacent load and its dependent use. */
    .macro update off
    lw      $t1,\off($t4)
    xor     $t0,$t0,$t1
    .endm
    .macro rotate
    sll     $t2,$t0,5
    addu    $t0,$t2,$t0
    .endm
    .macro line base,begin,end
    rotate
    .if \base == 0
    mfc0    $a0,$9
    .endif
    mfc0    \begin,$9
    update  \base
    mfc0    \end,$9
    rotate
    update  (\base+4)
    rotate
    update  (\base+8)
    rotate
    update  (\base+12)
    .endm
    .macro gap
    beqz    $t5,8f
     move   $t3,$t5
7:  addiu   $t3,$t3,-1
    bnez    $t3,7b
     nop
8:
    .endm
    line    0,$s0,$s1
    gap
    line    16,$s2,$s3
    gap
    line    32,$s4,$s5
    gap
    line    48,$s6,$s7
    mfc0    $v0,$9
    mfc0    $t3,$9
    lw      $t2,16($t6)
    mfc0    $t1,$9
    beqz    $t8,9f
     nop
    sw      $a3,16($t6)
    sync
    sw      $zero,0($t9)
9:  mfc0    $t4,$9
    sw      $s0,RR_LINE_CLOCKS+0($s8)
    sw      $s1,RR_LINE_CLOCKS+4($s8)
    sw      $s2,RR_LINE_CLOCKS+8($s8)
    sw      $s3,RR_LINE_CLOCKS+12($s8)
    sw      $s4,RR_LINE_CLOCKS+16($s8)
    sw      $s5,RR_LINE_CLOCKS+20($s8)
    sw      $s6,RR_LINE_CLOCKS+24($s8)
    sw      $s7,RR_LINE_CLOCKS+28($s8)
    sw      $v0,RR_STOP($s8)
    sw      $t3,RR_POST_LO($s8)
    sw      $t1,RR_POST_HI($s8)
    sw      $t2,RR_POST_WORD($s8)
    sw      $t4,RR_GATE_STOP($s8)
    sw      $t0,RR_HASH($s8)
    sw      $a0,RR_OPEN_PRE($s8)
    li      $t0,1
    sw      $t0,RR_DONE($s8)
.Lexit:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
.Lcritical_end:
    .org accu_refill_refresh_runner + RR_CODE_BYTES
