#include "cart_vi_store_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_sp_turn_gap,"a",@progbits
    .balign 16

    .macro cgt_store enabled
    .if \enabled
    sw      $s8,0($a0)
    .else
    nop
    .endif
    .endm

    .macro cgt_read real_load
    .if \real_load
    lw      $v1,0($s2)
    .else
    or      $v1,$gp,$zero
    .endif
    .endm

    /* Both read positions have the same operands. SW always uses $s8,
       independent of the result in $v1. See VR4300 UM §§4.3 and 4.9. */
    .macro cgt_variant gap,load,store,tail=0
    .rept CDS_COPIES
9:
    mfc0    $t2,$9
    or      $v0,$s8,$zero
    cgt_store \store*(1-\tail)
    .if \gap && !\tail
    nop
    cgt_read \load
    .else
    cgt_read \load
    nop
    .endif
    or      $a2,$t5,$zero
    or      $a3,$t8,$zero
    cgt_store \tail*\store*\gap
    cgt_store \tail*\store*(1-\gap)
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "Cart turn body size differs from its fixed stride"
    .endif
    .endr
    .endm

    .globl cgt_blocks,cgt_blocks_end
cgt_blocks:
    cgt_variant 0,0,0
    cgt_variant 0,0,1
    cgt_variant 0,1,0
    cgt_variant 0,1,1
    cgt_variant 1,0,0
    cgt_variant 1,0,1
    cgt_variant 1,1,0
    cgt_variant 1,1,1
    cgt_variant 0,0,0,1
    cgt_variant 0,0,1,1
    cgt_variant 1,0,0,1
    cgt_variant 1,0,1,1
cgt_blocks_end:
    .set pop
