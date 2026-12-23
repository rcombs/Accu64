#include "code_store_latch_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.code_store_latch,"a",@progbits
    .balign 32
    .globl csl_runner,csl_open,csl_close,csl_close_end
    .macro read_tag reg, offset
    cache   0x04,0(\reg)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

csl_runner:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    li      $s1,CSL_BODY
    lw      $s2,CSL_ISSUE($s0)
    lw      $s3,CSL_OPERAND($s0)
    lw      $s4,CSL_FLAGS($s0)
    lw      $s5,CSL_ENTRY($s0)
    lw      $s6,CSL_ORIGIN($s0)
    lw      $s7,CSL_PATCH($s0)
    lw      $a3,CSL_PHASE($s0)
    /* The argument-loading path from the shared phase dispatch to the
       first body stamp advances the phase by five clocks modulo six. */
    addiu   $a3,$a3,1
    sltiu   $t0,$a3,6
    addiu   $t0,$t0,-1
    andi    $t0,$t0,6
    subu    $a3,$a3,$t0

    li      $t0,CSL_RUNNER
    addiu   $t1,$t0,CSL_RUNNER_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,0($s1)
    cache   0x14,32($s1)
    cache   0x14,CSL_SEQUENCE($s1)
    cache   0x14,CSL_SENTINEL($s1)
    andi    $t0,$s4,CSL_OVERLAP_GROUP | CSL_PAIR_GROUP
    bnez    $t0,.Loverlap
     nop
    andi    $t0,$s4,CSL_INDEX_GROUP
    beqz    $t0,.Lbranch
     nop
    cache   0x14,CSL_INDEX_CLOSE($s1)
    cache   0x14,CSL_INDEX_CLOSE+32($s1)
    b       .Ltags
     nop
.Loverlap:
    /* Everything executed from the opening stamps through the closing
       triplet is resident before the refresh anchor. */
    .set csl_line, CSL_SEQUENCE+32
    .rept (CSL_OVERLAP_CLOSE+32-CSL_SEQUENCE)/32
    cache   0x14,csl_line($s1)
    .set csl_line, csl_line+32
    .endr
    b       .Ltags
     nop
.Lbranch:
    cache   0x14,CSL_BRANCH_CLOSE($s1)
    cache   0x14,CSL_BRANCH_CLOSE+32($s1)
    andi    $t0,$s4,CSL_WARM_TARGET
    beqz    $t0,.Lcold
     nop
    cache   0x14,0($s5)
    b       .Ltags
     cache  0x14,0($s7)
.Lcold:
    cache   0,0($s5)
    cache   0,0($s7)
.Ltags:
    andi    $t0,$s4,CSL_PAIR_HOT_LOAD
    beqz    $t0,1f
     nop
    /* The matched hot LW visits use the cached entry address in a3.
       This read runs before the refresh anchor and physical page prime. */
    lw      $t0,CSL_SEQUENCE($s1)
1:
    addiu   $t8,$s1,CSL_SENTINEL
    read_tag $s7,CSL_TAGS_BEFORE
    read_tag $s5,CSL_TAGS_BEFORE+4
    read_tag $t8,CSL_TAGS_BEFORE+8
    sync

    /* All preparation is finished before the BANK anchor. Launch well
       inside the line so neither a fetch nor the posted store opens
       in the refresh aperture. Count is half rate (VR4300 §6.3.3). */
    li      $t9,0xa4700010
    mfc0    $t1,$9
    lw      $t2,0($t9)
    addiu   $t6,$t1,16000
.Lbank:
    mfc0    $t3,$9
    lw      $t4,0($t9)
    mfc0    $t5,$9
    xor     $t7,$t2,$t4
    sll     $t7,$t7,15
    bltz    $t7,.Ledge
     subu   $t7,$t5,$t6
    move    $t1,$t3
    bltz    $t7,.Lbank
     move   $t2,$t4
    b       .Lreturn
     nop
.Ledge:
    /* Pair visits use the same RI edge direction. An opposite edge
       becomes the predecessor of the next poll. */
    andi    $t7,$s4,CSL_PAIR_GROUP
    beqz    $t7,.Lanchor
     sll    $t8,$t4,15
    bgez    $t8,.Lbank
     move   $t2,$t4
.Lanchor:
    sw      $t1,CSL_BANK_LO($s0)
    sw      $t5,CSL_BANK_HI($s0)
    sw      $t4,CSL_BANK_WORD($s0)
    addiu   $t1,$t5,CSL_BANK_LEAD
    sync
    andi    $t7,$s4,CSL_PAIR_GROUP
    beqz    $t7,1f
     lui    $t8,0x2000
    or      $t8,$t8,$s1
    /* Give the instruction refill the same physical page predecessor.
       Keep the prime before the phase gate and outside the timed body. */
    lw      $t7,CSL_PAIR_PRIME($t8)
    bnez    $t7,.Lreturn
     nop
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,1b
     nop
    bal     2f
     nop
2:  addiu   $t9,$ra,.Llaunch-2b
    accu_count_phase_jump $s6
    .rept   5
    nop
    .endr
.Llaunch:
    b       .Lbody
     nop

.Lbody:
    move    $a0,$s2
    move    $a1,$s3
    lui     $a2,0x3402            /* ORI v0,zero,2. Only its immediate changes. */
    ori     $a2,$a2,2
    move    $v0,$zero
    jalr    $s1
     move   $a3,$s5

    /* Store visibility is sampled independently after the closing
       Count triplet, before any tag writes or restoring the stack. */
    lui     $t9,0x2000
    or      $t9,$s7,$t9
    lw      $t6,0($t9)
    sw      $t0,CSL_STAMPS($s0)
    sw      $t1,CSL_STAMPS+4($s0)
    sw      $t2,CSL_STAMPS+8($s0)
    sw      $t3,CSL_STAMPS+12($s0)
    sw      $t4,CSL_STAMPS+16($s0)
    sw      $t5,CSL_STAMPS+20($s0)
    sw      $v0,CSL_EXECUTED($s0)
    sw      $v1,CSL_GUARD($s0)
    sw      $t6,CSL_BACKING($s0)
    addiu   $t8,$s1,CSL_SENTINEL
    read_tag $s7,CSL_TAGS_AFTER
    read_tag $s5,CSL_TAGS_AFTER+4
    read_tag $t8,CSL_TAGS_AFTER+8
    li      $t0,1
    sw      $t0,CSL_STAGE($s0)
.Lreturn:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .org csl_runner+CSL_RUNNER_BYTES

csl_open:
    /* The qualified 3/5 and 3/3 triplets recover CPU clocks. The
       measured interval starts at the last of these three stamps. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .org csl_open+CSL_SEQUENCE

csl_close:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    ori     $v1,$zero,CSL_RETURN_GUARD
    jr      $ra
     nop
csl_close_end:
    .set pop
