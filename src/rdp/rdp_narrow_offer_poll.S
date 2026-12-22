#include "rdp_narrow_offer.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.4.rdp_narrow_offer_poll,"ax",@progbits
    .balign 32
    .globl accu_narrow_offer_poll, accu_narrow_offer_store
    .ent accu_narrow_offer_poll

    .macro reach
1:  mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,1b
     nop
    .endm

    .macro snapshot output
    mfc0    $t1,$9
    lw      $t2,8($s3)
    lw      $t3,12($s3)
    lw      $t4,8($s4)
    lw      $t5,4($s3)
    mfc0    $t6,$9
    sw      $t1,\output+0($a0)
    sw      $t2,\output+4($a0)
    sw      $t3,\output+8($a0)
    sw      $t4,\output+12($a0)
    sw      $t5,\output+16($a0)
    sw      $t6,\output+20($a0)
    .endm

accu_narrow_offer_poll:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    li      $t0,RASTER_CODE
    addiu   $t1,$t0,NARROW_OFFER_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lw      $s0,RASTER_START($a0)
    lw      $s1,RASTER_END($a0)
    lui     $s2,0xa440
    lui     $s3,0xa410
    lui     $s4,0xa430
    li      $s5,2200000
    lw      $s6,NARROW_OFFER_FIRST_END($a0)
    lw      $s7,NARROW_OFFER_PIXEL_ADDRESS($a0)
    mfc0    $t8,$9
    lw      $t0,16($s2)
    move    $t9,$t8
.Ledge:
    mfc0    $t1,$9
    lw      $t2,16($s2)
    mfc0    $t3,$9
    andi    $t4,$t0,0x3fe
    xori    $t4,$t4,RASTER_PHASE-2
    andi    $t5,$t2,0x3fe
    xori    $t5,$t5,RASTER_PHASE
    or      $t4,$t4,$t5
    beqz    $t4,.Laligned
     subu   $t4,$t3,$t8
    move    $t0,$t2
    sltu    $t4,$t4,$s5
    bnez    $t4,.Ledge
     move   $t9,$t1
    b       .Lreturn
     nop
.Laligned:
    sw      $t0,RASTER_PREVIOUS($a0)
    sw      $t2,RASTER_LINE($a0)
    sw      $t9,RASTER_EDGE_LO($a0)
    sw      $t3,RASTER_EDGE_HI($a0)
    addiu   $t0,$t3,RASTER_AGE
    reach
    lw      $a3,16($s2)
    sw      $s0,0($s3)
    sync
    mfc0    $a1,$9
    sw      $s6,4($s3)
    sync
    mfc0    $a2,$9
    sw      $a3,RASTER_BEAM($a0)
    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)

    lw      $t0,NARROW_OFFER_TAP_AGE($a0)
    addu    $t0,$t0,$a2
    reach
    snapshot NARROW_OFFER_CUT
    mfc0    $t1,$9
    beqz    $s7,1f
     move   $t2,$zero
    lhu     $t2,0($s7)
1:  mfc0    $t6,$9
    sw      $t1,NARROW_OFFER_PIXEL+0($a0)
    sw      $t2,NARROW_OFFER_PIXEL+4($a0)
    sw      $t6,NARROW_OFFER_PIXEL+8($a0)

    addiu   $t0,$a2,NARROW_HANDOFF_AGE
    reach
    snapshot NARROW_OFFER_PRE
    mfc0    $t1,$9
accu_narrow_offer_store:
    sw      $s1,4($s3)                 /* Patched to OR r0,r0,r0 in the single-offer arm. */
    sync
    mfc0    $t6,$9
    sw      $t1,NARROW_OFFER_EXTENSION+0($a0)
    sw      $t6,NARROW_OFFER_EXTENSION+4($a0)

    addiu   $t0,$t6,RASTER_STEP
    li      $s5,FOOTPRINT_LIMIT
    move    $s6,$t6
    move    $t5,$zero
    move    $t6,$zero
    move    $t7,$zero
    move    $t8,$zero
    move    $s0,$zero
    move    $s2,$zero
    move    $v0,$zero
.Lpoll:
    reach
    mfc0    $t1,$9
    lw      $t2,8($s3)
    mfc0    $t3,$9
    lw      $t4,8($s4)
    mfc0    $t9,$9
    addiu   $v0,$v0,1
    bnez    $t6,.Lirq
     nop
    beql    $t2,$s1,.Lirq
     move   $t6,$t3
    move    $t5,$t1
    move    $t8,$t2
.Lirq:
    bnez    $s0,.Lnext
     andi   $v1,$t4,0x20
    beqzl   $v1,.Lnext
     move   $t7,$t3
    move    $s0,$t9
    move    $s2,$t4
.Lnext:
    beqz    $t6,.Ladvance
     nop
    bnez    $s0,.Ldone
     nop
.Ladvance:
    addiu   $t0,$t0,RASTER_STEP
    subu    $t9,$t0,$s6
    sltu    $t9,$t9,$s5
    bnez    $t9,.Lpoll
     nop
.Ldone:
    sw      $t5,RASTER_CURSOR_LO($a0)
    sw      $t6,RASTER_CURSOR_HI($a0)
    sw      $t7,RASTER_IRQ_LO($a0)
    sw      $s0,RASTER_IRQ_HI($a0)
    sw      $t2,RASTER_CURRENT($a0)
    sw      $s2,RASTER_MI($a0)
    sw      $v0,RASTER_POLLS($a0)
    sw      $t8,RASTER_LAST_ACTIVE($a0)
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
    .org accu_narrow_offer_poll + NARROW_OFFER_CODE_BYTES
    .end accu_narrow_offer_poll
