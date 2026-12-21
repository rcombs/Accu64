#include "rdp_vi_wrap_layout.h"

    .set noreorder
    .set noat
    .section .rodata.rdp_vi_wrap_launch,"a",@progbits
    .balign 32
    .globl accu_rdp_vi_wrap_launch

    .macro wait_count deadline
1:  mfc0    $v0,$9
    nop
    subu    $t6,$v0,\deadline
    bltz    $t6,1b
     nop
    .endm

    .macro warm_data base, bytes
    move    $t0,\base
    addiu   $t1,\base,\bytes
1:  lw      $t7,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop
    .endm

    .macro sample base, offset
    mfc0    $t0,$9
    lw      $t1,8($s1)
    lw      $t2,12($s1)
    lw      $t3,0($s1)
    lw      $t4,4($s1)
    lw      $t5,0($s3)
    lw      $t6,16($s2)
    mfc0    $t7,$9
    subu    $t0,$t0,$s4
    subu    $t7,$t7,$s4
    sw      $t0,\offset+WRAP_STATE_LO(\base)
    sw      $t7,\offset+WRAP_STATE_HI(\base)
    sw      $t3,\offset+WRAP_STATE_START(\base)
    sw      $t4,\offset+WRAP_STATE_END(\base)
    sw      $t1,\offset+WRAP_STATE_CURRENT(\base)
    sw      $t2,\offset+WRAP_STATE_STATUS(\base)
    sw      $t5,\offset+WRAP_STATE_MI(\base)
    sw      $t6,\offset+WRAP_STATE_BEAM(\base)
    .endm

    .macro latch bit, slot
    andi    $t0,$t8,\bit
    bnez    $t0,1f
     nop
    .set    word,0
    .rept   WRAP_STATE_BYTES/4
    lw      $t0,word($a0)
    lw      $t1,word($a1)
    sw      $t0,WRAP_EVENTS+\slot*2*WRAP_STATE_BYTES+word($s0)
    sw      $t1,WRAP_EVENTS+\slot*2*WRAP_STATE_BYTES+WRAP_STATE_BYTES+word($s0)
    .set    word,word+4
    .endr
    ori     $t8,$t8,\bit
1:
    .endm

/* a0: fixed plan with two cached sample slots, a1: warmed trial record.
   Keep the beam alignment, every offer and every observation in one image.
   The saved registers are accessed again only after measurement. */
accu_rdp_vi_wrap_launch:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    move    $s0,$a1
    move    $a3,$a0
    warm_data $a3, WRAP_PLAN_BYTES
    warm_data $s0, WRAP_TRIAL_BYTES
    lw      $a0,WRAP_PLAN_OLD_START($a3)
    lw      $a1,WRAP_PLAN_OLD_END($a3)
    lw      $a2,WRAP_PLAN_TIMEOUT($a3)
    lw      $s5,WRAP_PLAN_NEXT_START($a3)
    lw      $s6,WRAP_PLAN_NEXT_END($a3)
    lw      $s7,WRAP_PLAN_ENTER($a3)
    lui     $s1,0xa410
    lui     $s2,0xa440
    lui     $s3,0xa430
    bal     1f
     ori    $s3,$s3,8
1:  addiu   $t0,$ra,.Lalign-1b
    addiu   $t1,$t0,.Lwatch_end-.Lalign
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Lalign
     nop

    .balign 32
.Lalign:
    mfc0    $t4,$9
    lw      $t5,16($s2)
    addu    $t3,$t4,$a2
3:  mfc0    $t6,$9
    lw      $t7,16($s2)
    andi    $t8,$t5,0x3fe
    addiu   $t9,$zero,WRAP_LINE-2
    bne     $t8,$t9,4f
     andi   $t8,$t7,0x3fe
    addiu   $t9,$zero,WRAP_LINE
    beq    $t8,$t9,5f
     nop
4:  subu    $t8,$t6,$t3
    move    $t4,$t6
    bltz    $t8,3b
     move   $t5,$t7
    b       .Lreturn
     addiu  $v0,$zero,1

5:  mfc0    $t3,$9
    nop
    addiu   $t3,$t3,WRAP_SETTLE
    wait_count $t3
    mfc0    $s4,$9
    lui     $v1,0xa404
    lw      $v1,16($v1)
    addiu   $t3,$s4,WRAP_START_AGE
    wait_count $t3
    mfc0    $t0,$9
    sw      $a0,0($s1)
    sync
    mfc0    $t1,$9
    addiu   $t3,$s4,WRAP_END_AGE
    wait_count $t3
    mfc0    $t2,$9
    sw      $a1,4($s1)
    sync
    mfc0    $a1,$9
    subu    $t0,$t0,$s4
    subu    $t1,$t1,$s4
    subu    $t2,$t2,$s4
    subu    $a1,$a1,$s4
    sw      $s4,WRAP_EPOCH($s0)
    sw      $t4,WRAP_EDGE_LO($s0)
    sw      $t5,WRAP_LINE_BEFORE($s0)
    sw      $t7,WRAP_LINE_AFTER($s0)
    sw      $v1,WRAP_SP_BEFORE($s0)
    sw      $t0,WRAP_START_CLOCK($s0)
    sw      $t1,WRAP_START_CLOCK+4($s0)
    sw      $t2,WRAP_END_CLOCK($s0)
    sw      $a1,WRAP_END_CLOCK+4($s0)

    addiu   $t9,$s4,WRAP_NEXT_START_AGE-512
    wait_count $t9
    sample  $s0, WRAP_BEFORE_NEXT
    addiu   $t9,$s4,WRAP_NEXT_START_AGE
    wait_count $t9
    mfc0    $t0,$9
    beqz    $s5,6f
     nop
    sw      $s5,0($s1)
6:  sync
    mfc0    $t1,$9
    subu    $t0,$t0,$s4
    subu    $t1,$t1,$s4
    sw      $t0,WRAP_NEXT_START_CLOCK($s0)
    sw      $t1,WRAP_NEXT_START_CLOCK+4($s0)
    sample  $s0, WRAP_AFTER_START

    addiu   $t9,$s4,WRAP_NEXT_END_AGE
    wait_count $t9
    mfc0    $t0,$9
    sw      $s6,4($s1)
    sync
    mfc0    $t1,$9
    subu    $t0,$t0,$s4
    subu    $t1,$t1,$s4
    sw      $t0,WRAP_NEXT_END_CLOCK($s0)
    sw      $t1,WRAP_NEXT_END_CLOCK+4($s0)
    sample  $s0, WRAP_AFTER_NEXT

    addiu   $s5,$a3,WRAP_PLAN_SAMPLES
    addiu   $a0,$s0,WRAP_AFTER_START
    addiu   $a1,$s0,WRAP_AFTER_NEXT
    move    $t8,$zero
    addiu   $t9,$s4,WRAP_NEXT_END_AGE+WRAP_POLL
.Lpoll:
    lw      $t0,WRAP_STATE_STATUS($a1)
    nop
    andi    $t0,$t0,0x600
    bnez    $t0,7f
     nop
    latch   1,0

7:  lw      $t0,WRAP_STATE_CURRENT($a1)
    nop
    sltu    $t1,$t0,$s7
    bnez    $t1,8f
     sltu   $t1,$s6,$t0
    bnez    $t1,8f
     nop
    latch   2,1

8:  lw      $t0,WRAP_STATE_CURRENT($a1)
    nop
    bne     $t0,$s6,9f
     nop
    latch   4,2

9:  lw      $t0,WRAP_STATE_MI($a1)
    nop
    andi    $t0,$t0,0x20
    beqz    $t0,10f
     nop
    latch   8,3

10: xori    $t0,$t8,15
    beqz    $t0,.Lreturn
     move   $v0,$zero
    lw      $t0,WRAP_STATE_LO($a1)
    li      $t1,WRAP_LIMIT
    sltu    $t0,$t0,$t1
    beqz    $t0,.Lreturn
     addiu  $v0,$zero,2
    move    $a0,$a1
    bne     $a1,$s5,11f
     move   $a1,$s5
    addiu   $a1,$s5,WRAP_STATE_BYTES
11: wait_count $t9
    sample  $a1, 0
    b       .Lpoll
     addiu  $t9,$t9,WRAP_POLL

.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
.Lwatch_end:
    .org accu_rdp_vi_wrap_launch + WRAP_LAUNCH_BYTES
