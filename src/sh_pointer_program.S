#include "sh_pointer_layout.h"

    .set push
    .set noreorder
    .set nomacro
    .section .rodata.sh_pointer_image,"a",@progbits
    .balign 32

    /* Index Load Tag uses the same index for the target and victim. Keep
       TagLo/Hi intact and finish the uncached observer writes before timing. */
    .macro tags output
    mfc0    $t8,$28
    mfc0    $t9,$29
    move    $t0,$a0
    move    $t1,$a1
    addiu   $t2,$a3,\output
    addiu   $t3,$t0,SHP_NODES*SHP_LINE_BYTES
1:  cache   0x05,0($t0)
    nop
    nop
    mfc0    $t4,$28
    sw      $t4,0($t2)
    cache   0x05,0($t1)
    nop
    nop
    mfc0    $t4,$28
    sw      $t4,4($t2)
    addiu   $t0,$t0,SHP_LINE_BYTES
    addiu   $t1,$t1,SHP_LINE_BYTES
    bne     $t0,$t3,1b
     addiu  $t2,$t2,8
    mtc0    $t8,$28
    mtc0    $t9,$29
    sync
    .endm

    .globl sh_pointer_image, sh_pointer_body, sh_pointer_end
sh_pointer_image:
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,sh_pointer_image-1b
    addiu   $t1,$t0,SHP_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    tags    SHP_PRE_TAGS
    lw      $t3,SHP_LINE($a3)
    lui     $t8,0xa440
    lui     $t9,%hi(SHP_EDGE_TIMEOUT)
    addiu   $t9,$t9,%lo(SHP_EDGE_TIMEOUT)
    mfc0    $t6,$9
    move    $t5,$t6
    lw      $t4,16($t8)
.Lpoll:
    mfc0    $t7,$9
    lw      $t0,16($t8)
    andi    $t2,$t0,0x3fe
    bne     $t2,$t3,.Lnext
     andi   $t2,$t4,0x3fe
    addiu   $t2,$t2,2
    beq     $t2,$t3,.Ledge
     nop
.Lnext:
    subu    $t2,$t7,$t6
    sltu    $t2,$t2,$t9
    move    $t5,$t7
    bnez    $t2,.Lpoll
     move   $t4,$t0
    jr      $v1
     addiu  $v0,$zero,1
.Ledge:
    mfc0    $t2,$9
    sw      $t5,SHP_EDGE_LO($a3)
    sw      $t2,SHP_EDGE_HI($a3)
    sw      $t4,SHP_PREVIOUS($a3)
    sw      $t0,SHP_CURRENT($a3)
    addiu   $t2,$t2,SHP_AGE
    move    $t1,$zero               /* LW witness in the patched body */
    move    $v0,$zero
.Lwait:
    mfc0    $t3,$9
    subu    $t3,$t3,$t2
    bltz    $t3,.Lwait
     nop
    b       .Lopen
     nop

    .org sh_pointer_image + SHP_BODY_OFFSET - 40
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
sh_pointer_body:
    lw      $t0,4($a0)
    nop
    /* Slots 2..8 are written through KSEG1. Primary next-pointer LW is
       slot 5. The all-warm gap control moves that LW to slot 8. */
    .rept 7
    nop
    .endr
    xor     $v0,$v0,$t1
    addiu   $a2,$a2,-1
    bnez    $a2,sh_pointer_body
     nop
    .if (. - sh_pointer_body) != 4*SHP_LOOP_SLOTS
    .error "pointer body slot count changed"
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    sync
    mfc0    $t9,$9
    sw      $t3,SHP_STAMPS+0($a3)
    sw      $t4,SHP_STAMPS+4($a3)
    sw      $t5,SHP_STAMPS+8($a3)
    sw      $t6,SHP_STAMPS+12($a3)
    sw      $t7,SHP_STAMPS+16($a3)
    sw      $t8,SHP_STAMPS+20($a3)
    sw      $t9,SHP_ORDERED($a3)
    lui     $t8,0xa440
    lw      $t9,16($t8)
    mfc0    $t8,$9
    sw      $t9,SHP_BEAM($a3)
    sw      $t8,SHP_BEAM_END($a3)
    sw      $a0,SHP_POINTER($a3)
    sw      $v0,SHP_LOAD_XOR($a3)
    lui     $a0,%hi(0x80000000 | SHP_PREP_PHYS)
    addiu   $a0,$a0,%lo(0x80000000 | SHP_PREP_PHYS)
    tags    SHP_POST_TAGS
    jr      $v1
     move   $v0,$zero
    .org sh_pointer_image + SHP_CODE_BYTES
sh_pointer_end:
    .set pop
