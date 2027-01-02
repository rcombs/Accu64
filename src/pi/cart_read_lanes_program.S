#include "cart_read_lanes_layout.h"

    .set noreorder
    .set noat
    .section .rodata.cart_read_lanes,"a",@progbits
    .balign 32
    .globl prl_image,prl_access,prl_loads
prl_image:
    /* a0 is the aligned ROM address and a1 is the sample in RDRAM.
       The caller fills all I-cache lines before entering this copy. */
    lui     $t9,0xa460
    lui     $v0,(PRL_SEED_HIGH >> 16)
    ori     $v0,$v0,(PRL_SEED_HIGH & 0xffff)
    dsll32  $v0,$v0,0
    lui     $t1,(PRL_SEED_LOW >> 16)
    ori     $t1,$t1,(PRL_SEED_LOW & 0xffff)
    or      $v0,$v0,$t1

    move    $t7,$zero
    move    $t8,$zero
    move    $t4,$zero
    move    $t5,$zero
    move    $t6,$zero
    lw      $t3,16($t9)
    andi    $t0,$t3,7
    bnez    $t0,3f
     nop
    lw      $t4,4($t9)
prl_access:
    lw      $v0,0($a0)
    ori     $t7,$zero,1
    sync
    ori     $t1,$zero,2048

    /* A single cartridge operation precedes the drain. Between its
       completion and CART_ADDR there are only PI status reads. */
1:  lw      $t5,16($t9)
    andi    $t0,$t5,3
    beqz    $t0,2f
     addiu  $t1,$t1,-1
    bnez    $t1,1b
     nop
    b       3f
     nop
2:  lw      $t6,4($t9)
    ori     $t8,$zero,1

3:  sd      $v0,PRL_SAMPLE_VALUE($a1)
    sw      $t3,PRL_SAMPLE_STATUS_BEFORE($a1)
    sw      $t4,PRL_SAMPLE_CART_BEFORE($a1)
    sw      $t5,PRL_SAMPLE_STATUS_AFTER($a1)
    sw      $t6,PRL_SAMPLE_CART_AFTER($a1)
    sw      $t7,PRL_SAMPLE_LAUNCHED($a1)
    sw      $t8,PRL_SAMPLE_DRAINED($a1)
    jr      $ra
     nop
    .org prl_image + PRL_IMAGE_BYTES

/* The driver patches only the immediate of one of these actual loads. */
prl_loads:
    lw      $v0,0($a0)
    lb      $v0,0($a0)
    lbu     $v0,0($a0)
    lh      $v0,0($a0)
    lhu     $v0,0($a0)
    lwl     $v0,0($a0)
    lwr     $v0,0($a0)
