#include "hit_writeback_jump_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.hit_writeback_jump,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl hwj_image, hwj_end, hwj_hop, hwj_near, hwj_return, hwj_target, hwj_cache

    .macro tag op, base, offset
    cache   \op,0(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .macro tags offset
    li      $t9,HWJ_TARGET
    tag     0x04,$t9,\offset
    li      $t9,HWJ_CODE
    addiu   $t9,$t9,hwj_near-hwj_image
    tag     0x04,$t9,\offset+4
    li      $t9,HWJ_CODE
    addiu   $t9,$t9,hwj_return-hwj_image
    tag     0x04,$t9,\offset+8
    tag     0x05,$s1,\offset+12
    .endm

hwj_image:
    addiu   $sp,$sp,-72
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    move    $s0,$a0
    lw      $s1,HWJ_PLAN_DATA($a1)
    lw      $s2,HWJ_PLAN_PRIME($a1)
    lw      $s3,HWJ_PLAN_AGE($a1)
    lw      $s4,HWJ_PLAN_ORIGIN($a1)
    lw      $s5,HWJ_PLAN_PHASE($a1)
    lw      $s6,HWJ_PLAN_COLD($a1)
    lw      $t0,HWJ_PLAN_DIRTY($a1)
    lui     $s7,0x2000
    or      $s7,$s7,$s1
    lw      $t1,0($s1)
    beqz    $t0,1f
     nop
    li      $t1,HWJ_DIRTY_WORD
    sw      $t1,0($s1)
1:  lw      $t1,0($s7)
    sw      $t1,HWJ_OLD($s0)

    /* Save and read all external state before filling the complete
       trampoline. The target and near helper use disjoint I indices. */
    li      $t9,HWJ_CODE
    addiu   $t1,$t9,hwj_end-hwj_image
2:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,2b
     nop
    li      $t9,HWJ_TARGET
    cache   0x14,32($t9)
    cache   0x14,0($t9)
    beqz    $s6,7f
     nop
    cache   0x10,0($t9)
7:  tags HWJ_PRE

    sru_refresh_poll 4096
    sw      $v0,HWJ_EDGE($s0)
    sw      $t7,HWJ_EDGE+4($s0)
    beqz    $v1,.Lrestore
     addu   $t8,$t7,$s3
    lw      $t0,16($t9)
    sw      $t0,HWJ_RI($s0)
    sync
8:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,8b
     nop

    /* Prime the backing data page, then the chosen code-bank page.
       From here to the return stamps, state stays in registers. */
    lw      $t0,0($s7)
    lw      $v0,0($s2)
    move    $a3,$s5
    li      $t9,HWJ_CODE
    addiu   $t9,$t9,.Lpad-hwj_image+20
    accu_count_phase_jump $s4
.Lpad:
    .space 20,0
    b       .Lopen
     nop

    .balign 32
.Lopen:
    /* Count runs at half PClock (VR4300 UM §6.3.3). The 3/5 and
       3/3 stamp triplets determine both odd-clock endpoints. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9

    /* Exactly one NOP in this hot path can hold CACHE 0x19. The
       settled slot is 128 instructions before arrival, the shortest
       slot immediately precedes the final jump and its delay slot. */
    .rept HWJ_PREFIX
    nop
    .endr
hwj_hop:
    b       .Lnear
     nop
    .balign 32
hwj_near:
.Lnear:
    .rept HWJ_NEAR
    nop
    .endr
    .word   0x08000000 | (((HWJ_TARGET+16) >> 2) & 0x03ffffff)
     mfc0   $a0,$9

    .balign 32
hwj_return:
    nop
    nop
    mfc0    $t7,$9

    /* An ordered uncached read witnesses publication after the
       demand interval. The later tag and guard checks are separate. */
    lw      $v1,0($s7)
    sw      $t0,HWJ_COUNTS($s0)
    sw      $t1,HWJ_COUNTS+4($s0)
    sw      $t2,HWJ_COUNTS+8($s0)
    sw      $t5,HWJ_COUNTS+12($s0)
    sw      $t6,HWJ_COUNTS+16($s0)
    sw      $t7,HWJ_COUNTS+20($s0)
    sw      $a0,HWJ_LAUNCH($s0)
    sw      $v0,HWJ_PRIME($s0)
    sw      $v1,HWJ_BACKING($s0)
    lui     $t9,0xa470
    lw      $t0,16($t9)
    sw      $t0,HWJ_RI+4($s0)
    tags HWJ_POST
    li      $t0,1
    sw      $t0,HWJ_DONE($s0)
.Lrestore:
    /* Discard the scratch-only modified word in the NOP control. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    nop
    nop
    cache   0x09,0($s1)
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,72
    .balign 32
hwj_end:

hwj_target:
    .org hwj_target+16
    mfc0    $t5,$9
    nop
    .word   0x08000000 | (((HWJ_CODE+hwj_return-hwj_image) >> 2) & 0x03ffffff)
     mfc0   $t6,$9
    .org hwj_target+64

hwj_cache:
    cache   0x19,0($s1)
    .set pop
