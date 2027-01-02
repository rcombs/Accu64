#include "sp_consumer_endpoint_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_consumer_endpoint,"a",@progbits
    .balign 32
    .globl cep_image, cep_stores, cep_end
cep_image:
    nop                        /* Lead-cut entry includes this slot. */
    or    $v0,$a0,$zero
    .org cep_image+CEP_GROUP_OFFSET
    .macro cep_group offset, capture
1:
    or    $zero,$a0,$a1        /* IMEM SW, with one independent slot. */
    or    $zero,$a0,$a1        /* DMEM SW, immediately before LW. */
    lw    $t2,\offset($a1)
    sll   $t3,$v0,1            /* Spaced order. */
    xor   $t4,$t2,$a0
    xor   $v0,$t3,$t4
    .ifc \capture,hi
    mthi  $t2
    .endif
    .ifc \capture,lo
    mtlo  $t2
    .endif
    .org 1b+CEP_GROUP_BYTES
    .endm
    cep_group 0,hi
    cep_group 4,lo
    cep_group 8,none
    .org cep_image+CEP_IMAGE_BYTES

cep_stores:
    sw    $a0,0($a1)
    sw    $a0,4($a1)
    sw    $a0,8($a1)
cep_end:
    sync
    jr    $ra
     nop
