#include "vr4300_md_layout.h"

    .set push
    .set mips3
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_md_image, accu_md_body, accu_md_drain, accu_md_end

accu_md_image:
    /* Warm the entire sequence through the return after reaching scratch. */
    lui     $10,%hi(MD_CODE)
    addiu   $10,$10,%lo(MD_CODE)
    addiu   $11,$10,MD_CODE_BYTES
1:  cache   0x14,0($10)
    addiu   $10,$10,32
    bne     $10,$11,1b
     nop
    ld      $8,MD_A($4)
    ld      $9,MD_B($4)
    ld      $10,MD_EXPECT_LO($4)
    ld      $11,MD_SEED_LO($4)
    ld      $24,MD_SEED_HI($4)
    dmtc1   $8,$f0
    dmtc1   $9,$f2
    dmtc1   $10,$f12
    .irp reg,4,5,6,7,8,9,10,11
    dmtc1   $11,$f\reg
    .endr
    mtlo    $11
    mthi    $24
    ctc1    $zero,$31
    or      $6,$zero,$zero
    ori     $5,$zero,MD_REPEATS
    mfc0    $10,$9
    nop
    nop
    mfc0    $11,$9
    nop
    nop
    nop
    nop
    mfc0    $24,$9
    nop
    nop
    nop
accu_md_body:
    .space MD_SLOTS * 4
    addiu   $5,$5,-1
    bne     $5,$zero,accu_md_body
     nop
    mfc0    $25,$9
accu_md_drain:
    /* The installer selects HI/LO reads or a transfer from the last FPR. */
    mflo    $2
    mfhi    $3
    mfc0    $8,$9
    nop
    nop
    mfc0    $9,$9
    nop
    nop
    mfc0    $7,$9
    sw      $10,MD_STAMPS+0($4)
    sw      $11,MD_STAMPS+4($4)
    sw      $24,MD_STAMPS+8($4)
    sw      $8,MD_STAMPS+12($4)
    sw      $9,MD_STAMPS+16($4)
    sw      $7,MD_STAMPS+20($4)
    sw      $25,MD_DRAIN($4)
    sd      $2,MD_LO($4)
    sd      $3,MD_HI($4)
    .irp reg,12,13,14,15
    sd      $\reg,MD_CONSUMED+8*(\reg-12)($4)
    .endr
    .irp reg,4,5,6,7,8,9,10,11
    sdc1    $f\reg,MD_FPRS+8*(\reg-4)($4)
    .endr
    cfc1    $2,$31
    sw      $6,MD_WORK($4)
    sw      $2,MD_FCSR($4)
    jr      $ra
     nop
    .org accu_md_image + MD_CODE_BYTES
accu_md_end:
    .set pop
