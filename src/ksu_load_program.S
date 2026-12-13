#include "ksu_load_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ksu_load_image,"a",@progbits
    .balign 32
    .globl accu_ksu_image,accu_ksu_lw,accu_ksu_image_end
accu_ksu_image:
    /* a0 is the KSEG0 word, a1 the test Status, a2 the masked
       caller Status, and a3 the result pointer used after recovery. */
    lui     $v0,(KSU_SENTINEL >> 16)
    ori     $v0,$v0,(KSU_SENTINEL & 0xffff)
    or      $v1,$zero,$zero
    or      $t0,$zero,$zero
    mtc0    $a1,$12
    .rept 8
    nop
    .endr
accu_ksu_lw:
    lw      $v0,0($a0)
    ori     $v1,$zero,1
    mfc0    $t0,$12
    mtc0    $a2,$12
    .rept 8
    nop
    .endr
    sd      $v0,KSU_OUT_VALUE($a3)
    sw      $v1,KSU_OUT_NORMAL($a3)
    jr      $ra
     sw     $t0,KSU_OUT_STATUS($a3)
accu_ksu_image_end:
    .org accu_ksu_image + KSU_IMAGE_BYTES,0

    .section .text.ksu_load_recovery,"ax",@progbits
    .balign 16
    .globl accu_ksu_recover
    .ent accu_ksu_recover
accu_ksu_recover:
    /* ERET from the exception handler has already restored kernel Status. */
    sd      $v0,KSU_OUT_VALUE($a3)
    sw      $v1,KSU_OUT_NORMAL($a3)
    jr      $ra
     sw     $zero,KSU_OUT_STATUS($a3)
    .end accu_ksu_recover
    .set pop
