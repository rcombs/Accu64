#include "rdp_compare_scanout_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.3.blend_scanout_launch,"ax",@progbits
    .balign 32
    .globl accu_blend_scanout_launch
    .ent accu_blend_scanout_launch
accu_blend_scanout_launch:
    move    $v0,$ra
    bal     .Lbase
     nop
.Lbase:
    addiu   $t0,$ra,accu_blend_scanout_launch-.Lbase
    addiu   $t1,$t0,BLEND_LAUNCH_CODE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync

    lw      $a1,BLEND_FROM($a0)
    lw      $a2,BLEND_END($a0)
    lui     $a3,0xa440
    lui     $v1,0xa410
    li      $t7,2200000
    mfc0    $t8,$9
    lw      $t0,16($a3)
    move    $t9,$t8
.Ledge:
    mfc0    $t1,$9
    lw      $t2,16($a3)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
    xori    $t4,$t4,BLEND_HALF_LINE-2
    andi    $t5,$t2,0x3fe
    xori    $t5,$t5,BLEND_HALF_LINE
    or      $t4,$t4,$t5
    beqz    $t4,.Lmatched
     subu   $t4,$t3,$t8
    move    $t0,$t2
    sltu    $t4,$t4,$t7
    bnez    $t4,.Ledge
     move   $t9,$t1
    jr      $v0
     move   $ra,$v0

.Lmatched:
    sw      $t0,BLEND_PREVIOUS($a0)
    sw      $t2,BLEND_LINE($a0)
    sw      $t9,BLEND_EDGE_LO($a0)
    sw      $t3,BLEND_EDGE_HI($a0)
    addiu   $t4,$t3,BLEND_OFFER_AGE
    sw      $a1,0($v1)
    sync
.Lgate:
    mfc0    $t0,$9
    subu    $t0,$t0,$t4
    bltz    $t0,.Lgate
     nop
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
    sw      $a2,4($v1)
    sync
    mfc0    $t3,$9
    lw      $t4,16($a3)
    mfc0    $t5,$9

    sw      $t0,BLEND_BEAM_LO($a0)
    sw      $t1,BLEND_BEAM_BEFORE($a0)
    sw      $t2,BLEND_OFFER_LO($a0)
    sw      $t3,BLEND_OFFER_HI($a0)
    sw      $t4,BLEND_BEAM_AFTER($a0)
    sw      $t5,BLEND_BEAM_HI($a0)
    jr      $v0
     move   $ra,$v0
    .org accu_blend_scanout_launch + BLEND_LAUNCH_CODE_BYTES
    .end accu_blend_scanout_launch
