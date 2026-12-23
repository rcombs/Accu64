/* One action at each requested CURRENT edge. The caller supplies a
 * distinct row per call. No stack or data references between warming
 * this small relocated image and the ordered completion of the action. */
#include "vi_contended_line_layout.h"
#include "vi_staged_write_layout.h"
    .section .rodata.vo_raster,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vo_raster_image
vo_raster_image:
    /* a0 destination, a1 beam, a2 operation, a3 light or dark */
    li      $t0,VLC_CODE
    addiu   $t1,$t0,.Lend-vo_raster_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa440
    li      $t1,0x08430843
    li      $t2,0xf7bdf7bd
    li      $t3,VSW_SLOT
    beqz    $a3,2f
     nop
    move    $t4,$t1
    move    $t1,$t2
    move    $t2,$t4
    li      $t3,8
2:  move    $t5,$zero
    move    $t6,$zero
    lui     $v1,16
    mfc0    $t7,$9
3:  lw      $t4,16($t0)
    mfc0    $t8,$9
    andi    $t4,$t4,1022
    beq     $t4,$a1,4f
     subu   $v0,$t8,$t7
    sltu    $v0,$v0,$v1
    bnez    $v0,3b
     nop
    jr      $ra
     move   $v0,$zero
4:  andi    $v0,$a2,8
    beqz    $v0,.Lselect
     andi   $v0,$a2,4

    .macro group base,word
    li      $v1,255
    .irp lane,0,1,2,3
    addiu   $t4,$zero,\base+\lane
    sw      $t4,56($t0)
    .if \lane < 2
    sw      \word,60($t0)
    .elseif \lane == 2
    sw      $v1,60($t0)
    .else
    sw      $zero,60($t0)
    .endif
    .endr
    .endm
    beqz    $v0,5f
     nop
    group   88,$t2
5:  group   24,$t1
    b       .Lread
     nop
.Lselect:
    beqz    $v0,.Lread
     nop
    sw      $t3,56($t0)
.Lread:
    andi    $v0,$a2,1
    beqz    $v0,6f
     andi   $t4,$a2,2
    lw      $t5,56($t0)
6:  beqz    $t4,7f
     nop
    lw      $t6,60($t0)
7:  sync
    lw      $t3,0($t0)
    mfc0    $t9,$9
    lw      $t4,16($t0)
    sw      $t8,0($a0)
    sw      $t9,4($a0)
    sw      $t5,8($a0)
    sw      $t6,12($a0)
    sw      $t4,16($a0)
    jr      $ra
     move   $v0,$t3
    .purgem group
    .balign 32
.Lend:
    .space VSW_IMAGE_BYTES-(.-vo_raster_image)
    .set pop
