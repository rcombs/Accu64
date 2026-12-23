/* One timed CPU offer, followed by a wait for vertical blank. The delay
 * is from the observed CURRENT edge. Keep all timing state in registers
 * until vertical blank. See docs/vi-output-banks.md and the 2720 controls. */
#include "vi_staged_write_layout.h"
#include "vi_contended_line_layout.h"
    .section .rodata.vo_write,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vo_write_image
vo_write_image:
    /* a0 = output, a1 = Count delay, a2 = mask | bank, a3 = CURRENT target */
    li      $t0,VLC_CODE
    addiu   $t1,$t0,.Lend-vo_write_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa440
    li      $t9,0xf7bdf7bd       /* Four light RGBA16 or two pink RGBA32 pixels */
    mfc0    $t5,$9
    move    $t1,$t5
    lui     $v1,16
    addiu   $t8,$a3,-2
2:  mfc0    $t3,$9
    lw      $t4,16($t0)
    mfc0    $t2,$9
    andi    $t4,$t4,1022
    bne     $t4,$t8,3f
     subu   $v0,$t2,$t5
    move    $t1,$t3
3:  beq     $t4,$a3,4f
     sltu   $v0,$v0,$v1
    bnez    $v0,2b
     nop
    b       .Ltimeout
     nop
4:  mfc0    $t3,$9
    subu    $t3,$t3,$t2
    sltu    $t3,$t3,$a1
    bnez    $t3,4b
     andi   $v1,$a2,64          /* Poll timeout is dead. Same schedule for both banks. */
    lw      $t4,16($t0)
    andi    $t4,$t4,1022
    bne     $t4,$a3,.Ltimeout
     nop
    mfc0    $t6,$9
    beqz    $a2,.Lfence
     move   $t7,$t6
    .macro issue lane,word
    addiu   $t3,$v1,VSW_SLOT+\lane
    sw      $t3,56($t0)
    andi    $t3,$a2,(1 << \lane)
    beqz    $t3,8f
     nop
    .if \lane == 3
    mfc0    $t7,$9
    .endif
    sw      \word,60($t0)
8:
    .endm
    issue   0,$t9
    issue   1,$t9
    li      $t9,255
    issue   2,$t9
    /* Do not even select lane 3 in the three-lane control. */
    andi    $t3,$a2,24
    beqz    $t3,.Lfence
     nop
    issue   3,$zero
.Lfence:
    sync
    lw      $t8,0($t0)
    mfc0    $t9,$9
    lw      $t3,16($t0)
5:  lw      $t4,16($t0)
    mfc0    $v0,$9
    subu    $v0,$v0,$t1
    ori     $v1,$zero,61000
    sltu    $v0,$v0,$v1
    beqz    $v0,.Ltimeout
     andi   $t4,$t4,1022
    sltiu   $v0,$t4,VSW_STOP_BEAM
    bnez    $v0,5b
     nop
    sync
    sw      $t1,0($a0)
    sw      $t2,4($a0)
    sw      $t6,8($a0)
    sw      $t7,12($a0)
    sw      $t9,16($a0)
    sw      $t3,20($a0)
    sw      $t4,24($a0)
    sw      $t8,28($a0)
    jr      $ra
     li     $v0,1
.Ltimeout:
    jr      $ra
     move   $v0,$zero
    .purgem issue
    .balign 32
.Lend:
    .space VSW_IMAGE_BYTES-(.-vo_write_image)
    .set pop
