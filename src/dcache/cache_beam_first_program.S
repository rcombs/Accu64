#include "cache_beam_copy.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_timing.cache_beam_first_program,"ax",@progbits
    .balign 32
    .globl accu_cache_beam_first_work, accu_cache_beam_first_work_end
    .globl accu_cache_beam_first_pre_slot, accu_cache_beam_first_demand_slot
    .ent accu_cache_beam_first_work
/* Keep every value in registers from the initial beam poll through
   the independent ending VI_CURRENT sample. */
accu_cache_beam_first_work:
    addiu   $sp,$sp,-72
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    move    $s0,$a0
    lw      $s1,BEAM_FIRST_ADDR($s0)
    lw      $s2,BEAM_FIRST_PRE_ADDR($s0)
    lw      $s3,BEAM_FIRST_PHASE($s0)
    lw      $t9,BEAM_FIRST_LEAD($s0)
    lw      $t5,BEAM_FIRST_TIMEOUT($s0)
    lw      $t4,BEAM_FIRST_WRITE($s0)
    mfc0    $a1,$28
    mfc0    $a2,$29
    cache   0x05,0($s1)
    nop
    nop
    nop
    mfc0    $fp,$28

    lui     $a3,0xa440
    mfc0    $t6,$9
    lw      $v1,16($a3)
    move    $s4,$t6
1:  mfc0    $t0,$9
    lw      $t1,16($a3)
    andi    $v0,$t1,0x3fe
    li      $t7,102
    bne     $v0,$t7,2f
     andi   $v0,$v1,0x3fe
    li      $t7,100
    beq     $v0,$t7,3f
     nop
2:  subu    $v0,$t0,$t6
    sltu    $v0,$v0,$t5
    move    $s4,$t0
    bnez    $v0,1b
     move   $v1,$t1
    b       6f
     move   $v0,$zero

3:  mfc0    $s5,$9
    subu    $t9,$s3,$t9
4:  mfc0    $t0,$9
    subu    $v0,$t0,$s5
    sltu    $v0,$v0,$t9
    bnez    $v0,4b
     nop
    mfc0    $t6,$9
accu_cache_beam_first_pre_slot:
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    mfc0    $t7,$9
5:  mfc0    $t0,$9
    subu    $v0,$t0,$s5
    sltu    $v0,$v0,$s3
    bnez    $v0,5b
     nop

    mfc0    $s6,$9
accu_cache_beam_first_demand_slot:
    lw      $t4,0($s1)
    or      $t4,$t4,$zero
    mfc0    $s7,$9

    mfc0    $t8,$9
    lw      $t5,16($a3)
    mfc0    $t9,$9

    cache   0x05,0($s1)
    nop
    nop
    nop
    mfc0    $t0,$28
    mtc0    $a1,$28
    mtc0    $a2,$29

    sw      $fp,BEAM_FIRST_TAG_BEFORE($s0)
    sw      $t0,BEAM_FIRST_TAG_AFTER($s0)
    sw      $s4,BEAM_FIRST_EDGE($s0)
    sw      $s5,BEAM_FIRST_EDGE+4($s0)
    sw      $v1,BEAM_FIRST_EDGE+8($s0)
    sw      $t1,BEAM_FIRST_EDGE+12($s0)
    sw      $t6,BEAM_FIRST_PRE($s0)
    sw      $t7,BEAM_FIRST_PRE+4($s0)
    sw      $t2,BEAM_FIRST_PRE_VALUE($s0)
    sw      $s6,BEAM_FIRST_DEMAND($s0)
    sw      $s7,BEAM_FIRST_DEMAND+4($s0)
    sw      $t4,BEAM_FIRST_VALUE($s0)
    sw      $t8,BEAM_FIRST_END($s0)
    sw      $t9,BEAM_FIRST_END+4($s0)
    sw      $t5,BEAM_FIRST_END_VI($s0)
    b       7f
     li     $v0,1

6:  mtc0    $a1,$28
    mtc0    $a2,$29
7:  ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    jr      $ra
     addiu  $sp,$sp,72
    .end accu_cache_beam_first_work
accu_cache_beam_first_work_end:

    .globl accu_cache_beam_first_cause, accu_cache_beam_first_sw
accu_cache_beam_first_cause:
    mfc0    $t2,$13
accu_cache_beam_first_sw:
    sw      $t4,0($s1)

#include "cache_row_age.h"

    .section .text.accu64.after_scopes.final.3.cache_row_age_program,"ax",@progbits
    .balign 32
    .globl accu_cache_row_age_work, accu_cache_row_age_work_end
    .ent accu_cache_row_age_work

    .macro row_tag address,offset
    cache   0x05,0(\address)
    nop
    nop
    nop
    mfc0    $t4,$28
    nop
    sw      $t4,\offset($sp)
    .endm

accu_cache_row_age_work:
    /* Use a fixed, disjoint scratch frame. The predecessor's alias
       changes between arms while both load PCs stay fixed. */
    move    $a3,$sp
    move    $sp,$a0
    mfc0    $t4,$28
    mfc0    $t5,$29
    sw      $t4,ROW_SAVED_TAGLO($sp)
    sw      $t5,ROW_SAVED_TAGHI($sp)
    lw      $t0,ROW_PREDECESSOR($sp)
    lw      $t1,ROW_DEMAND($sp)
    lw      $t2,ROW_TRIGGER($sp)
    lw      $t3,ROW_SPACING($sp)
    sll     $a2,$t0,3
    srl     $a2,$a2,3
    lui     $t4,0x8000
    or      $a2,$a2,$t4
    row_tag $a2,ROW_PRE_TAG
    row_tag $t1,ROW_DEMAND_TAG
    .balign 32
1:  mfc0    $t4,$9
    subu    $t4,$t4,$t2
    bltz    $t4,1b
     nop
    mfc0    $a1,$9
    mfc0    $t5,$9
    lw      $v0,0($t0)
    xori    $v0,$v0,0x5e37
    mfc0    $t6,$9
    mfc0    $t9,$9
    addu    $t3,$t3,$t6
    addiu   $t3,$t3,-2
2:  mfc0    $t4,$9
    subu    $t4,$t4,$t3
    bltz    $t4,2b
     nop
    mfc0    $a2,$9
    mfc0    $t7,$9
    lw      $v1,0($t1)
    xori    $v1,$v1,0x5e37
    mfc0    $t8,$9
    mfc0    $t2,$9
    sw      $t5,ROW_PRE_OPEN($sp)
    sw      $t6,ROW_PRE_CLOSE($sp)
    sw      $t7,ROW_DEMAND_OPEN($sp)
    sw      $t8,ROW_DEMAND_CLOSE($sp)
    sw      $v0,ROW_PRE_VALUE($sp)
    sw      $v1,ROW_DEMAND_VALUE($sp)
    sw      $a1,ROW_PRE_ADJACENT($sp)
    sw      $a2,ROW_DEMAND_ADJACENT($sp)
    sw      $t9,ROW_PRE_CLOSING($sp)
    sw      $t2,ROW_DEMAND_CLOSING($sp)
    sll     $a2,$t0,3
    srl     $a2,$a2,3
    lui     $t4,0x8000
    or      $a2,$a2,$t4
    row_tag $a2,ROW_PRE_TAG_AFTER
    row_tag $t1,ROW_DEMAND_TAG_AFTER
    lw      $t4,ROW_SAVED_TAGLO($sp)
    lw      $t5,ROW_SAVED_TAGHI($sp)
    mtc0    $t4,$28
    mtc0    $t5,$29
    jr      $ra
     move   $sp,$a3
    .balign 32
accu_cache_row_age_work_end:
    .end accu_cache_row_age_work
