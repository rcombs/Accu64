#include "rdp_raster_service.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_timing.raster_service_poll,"ax",@progbits
    .balign 32
    .globl accu_raster_service_poll
    .ent accu_raster_service_poll
accu_raster_service_poll:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    li      $t0,RASTER_CODE
    addiu   $t1,$t0,RASTER_CODE_BYTES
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
.Llaunch:
    mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,.Llaunch
     nop
    lw      $a3,16($s2)
    sw      $s0,0($s3)
    sync
    mfc0    $a1,$9
    sw      $s1,4($s3)
    sync
    mfc0    $a2,$9

    /* Offsets in Count from the observed END write. Use separate
       cursor and MI bounds even when both change at one aperture. */
    addiu   $t0,$a2,RASTER_STEP
    move    $t5,$zero                  /* Last nonterminal lower bound */
    move    $t6,$zero                  /* First terminal upper bound */
    move    $t7,$zero                  /* Last clear MI lower bound */
    move    $t8,$zero                  /* Last active CURRENT word */
    move    $s0,$zero                  /* First asserted MI upper bound */
    move    $s2,$zero                  /* Raw MI word at first assertion */
    move    $v0,$zero
    li      $s5,RASTER_LIMIT
.Lpoll_wait:
    mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,.Lpoll_wait
     nop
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
    bnez    $v1,.Lseen
     nop
    b       .Lnext
     move   $t7,$t3
.Lseen:
    move    $s0,$t9
    move    $s2,$t4
.Lnext:
    beqz    $t6,.Ladvance
     nop
    bnez    $s0,.Ldone
     nop
.Ladvance:
    addiu   $t0,$t0,RASTER_STEP
    subu    $t9,$t0,$a2
    sltu    $t9,$t9,$s5
    bnez    $t9,.Lpoll_wait
     nop
.Ldone:
    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)
    sw      $a3,RASTER_BEAM($a0)
    sw      $t5,RASTER_CURSOR_LO($a0)
    sw      $t6,RASTER_CURSOR_HI($a0)
    sw      $t7,RASTER_IRQ_LO($a0)
    sw      $s0,RASTER_IRQ_HI($a0)
    sw      $t2,RASTER_CURRENT($a0)
    sw      $s2,RASTER_MI($a0)
    sw      $v0,RASTER_POLLS($a0)
    sw      $t8,RASTER_LAST_ACTIVE($a0)
.Lreturn:
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .org accu_raster_service_poll + RASTER_CODE_BYTES
    .end accu_raster_service_poll
