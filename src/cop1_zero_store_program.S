#include "cop1_zero_store_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_zsu_image,accu_zsu_open,accu_zsu_body,accu_zsu_close,accu_zsu_end

    .macro tags icache,dcache
    li      $t0,ZSU_CODE+ZSU_FIRST_I_OFF
    addiu   $t1,$t0,32*ZSU_I_LINES
    addiu   $t2,$a0,\icache
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)

    cache   0x05,ZSU_OUT($a0)
    nop
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\dcache($a0)
    cache   0x05,ZSU_OUT+16($a0)
    nop
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\dcache+4($a0)
    .endm

accu_zsu_image:
    mfc0    $t8,$28
    mfc0    $t9,$29
    li      $t0,ZSU_CODE
    addiu   $t1,$t0,ZSU_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    mtc1    $a1,$f0
    mtc1    $a2,$f2
    lw      $t0,ZSU_EXPECTED($a0)
    li      $t1,ZSU_POISON
    li      $t2,ZSU_STORE_SEED
    mtc1    $t0,$f12
    .irp lane,0,1,2,3,4,5,6,7
    sw      $t2,ZSU_OUT+4*\lane($a0)
    .endr
    .irp reg,4,5,6,7,8,9,10,11
    mtc1    $t1,$f\reg
    .endr
    ctc1    $zero,$31
    sync
    tags    ZSU_IPRE,ZSU_DPRE

    li      $t6,ZSU_REPEATS
    li      $a1,ZSU_CODE+ZSU_OPEN_OFF
    li      $v0,ZSU_CODE
    addiu   $v0,$v0,.Lphase-accu_zsu_image
    /* Change one cached instruction of entry time before the opening triple. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    subu    $t2,$t1,$t0
    addiu   $t2,$t2,-1
    andi    $t2,$t2,1
    xor     $t2,$t2,$a3
    sll     $t2,$t2,2
    addu    $t2,$t2,$v0
    nop
    jr      $t2
     nop
.Lphase:
    nop
    jr      $a1
     nop

    .org accu_zsu_image + ZSU_OPEN_OFF
accu_zsu_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    nop
    nop
    nop

accu_zsu_body:
    /* Patched to a dense train or eight four-slot arithmetic/store groups. */
    .space  4*4*ZSU_LANES
    addiu   $t6,$t6,-1
    bnez    $t6,accu_zsu_body
     nop
accu_zsu_close:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sync
    mfc0    $t6,$9

    sw      $t0,ZSU_STAMPS($a0)
    sw      $t1,ZSU_STAMPS+4($a0)
    sw      $t2,ZSU_STAMPS+8($a0)
    sw      $t3,ZSU_STAMPS+12($a0)
    sw      $t4,ZSU_STAMPS+16($a0)
    sw      $t5,ZSU_STAMPS+20($a0)
    sw      $t6,ZSU_DRAIN($a0)
    cfc1    $t0,$31
    mfc1    $t1,$f0
    mfc1    $t2,$f2
    sw      $t0,ZSU_FCSR($a0)
    sw      $t1,ZSU_SOURCE($a0)
    sw      $t2,ZSU_SOURCE+4($a0)
    .irp reg,4,5,6,7,8,9,10,11
    swc1    $f\reg,ZSU_RESULT+4*(\reg-4)($a0)
    .endr
    tags    ZSU_IPOST,ZSU_DPOST
    mtc0    $t8,$28
    mtc0    $t9,$29
    nop
    jr      $ra
     nop
    .org accu_zsu_image + ZSU_CODE_BYTES
accu_zsu_end:
    .set pop
