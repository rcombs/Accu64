#include "ai_graphics_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.3.ai_graphics_poll,"ax",@progbits
    .balign 32
    .globl accu_ai_graphics_poll
    .ent accu_ai_graphics_poll
accu_ai_graphics_poll:
    addiu   $sp,$sp,-32
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    bal     .Laddress
     nop
.Laddress:
    addiu   $t0,$ra,accu_ai_graphics_poll-.Laddress
    addiu   $t1,$t0,AI_GRAPHICS_CODE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync
    lw      $t0,AG_REG($a0)
    lw      $t1,AG_MASK($a0)
    lw      $t2,AG_THRESHOLD($a0)
    lw      $t3,AG_INVERT($a0)
    lw      $t4,AG_DEADLINE($a0)
    move    $t5,$zero
    move    $v0,$zero
    move    $v1,$zero
    move    $a1,$zero
    move    $a2,$zero
    move    $s0,$zero
    move    $s1,$zero

    /* One chosen read per iteration. Save both bounds in registers
       until the first positive sample or the bounded exit. */
    .balign 32
.Lpoll:
    mfc0    $t6,$9
    lw      $t7,0($t0)
    mfc0    $t8,$9
    subu    $t9,$t8,$t4
    bgez    $t9,.Ltimeout
     addiu  $t5,$t5,1
    and     $s2,$t7,$t1
    sltu    $t9,$s2,$t2
    xor     $t9,$t9,$t3
    beqz    $t9,.Ldone
     nop
    move    $v0,$t6
    move    $v1,$t8
    beqz    $s2,.Lpoll
     move   $a1,$t7
    move    $a2,$t6
    move    $s0,$t8
    b       .Lpoll
     move   $s1,$t7
.Ltimeout:
    move    $t6,$zero
    move    $t7,$zero
    move    $t8,$zero
.Ldone:
    sw      $v0,AG_NEGATIVE($a0)
    sw      $v1,AG_NEGATIVE+4($a0)
    sw      $a1,AG_NEGATIVE+8($a0)
    sw      $a2,AG_NONZERO($a0)
    sw      $s0,AG_NONZERO+4($a0)
    sw      $s1,AG_NONZERO+8($a0)
    sw      $t6,AG_POSITIVE($a0)
    sw      $t8,AG_POSITIVE+4($a0)
    sw      $t7,AG_POSITIVE+8($a0)
    sw      $t5,AG_POLLS($a0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .org accu_ai_graphics_poll + AG_OFFER_OFFSET
    .end accu_ai_graphics_poll
    .globl accu_ai_graphics_offer
    .ent accu_ai_graphics_offer
accu_ai_graphics_offer:
    lw      $t1,AG_OFFER_ADDRESS($a0)
    lw      $t2,AG_OFFER_LENGTH($a0)
    lw      $t3,AG_OFFER_DEADLINE($a0)
    lui     $t0,0xa450
    sw      $t1,0($t0)
    sync
.Loffer_wait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t3
    bltz    $t4,.Loffer_wait
     nop
    mfc0    $t5,$9
    sw      $t2,4($t0)
    sync
    mfc0    $t6,$9
    sw      $t5,AG_OFFER_ISSUE($a0)
    sw      $t6,AG_OFFER_RETURN($a0)
    jr      $ra
     nop
    .org accu_ai_graphics_poll + AI_GRAPHICS_CODE_BYTES
    .end accu_ai_graphics_offer
