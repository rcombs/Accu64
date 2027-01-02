#include "sp_prebranch_window_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_prebranch_window,"a",@progbits
    .balign 32
    .globl pbw_image, pbw_routes, pbw_store, pbw_leg, pbw_return
pbw_image:
    or    $v0,$zero,$zero
    .org pbw_image+PBW_GROUP_OFFSET
    .rept 2
1:
    .space PBW_STORE_SLOT,0
    or    $zero,$a0,$a1          /* Matched pre-branch register slot. */
    nop
     xori $v0,$v0,PBW_DELAY_TAG
    /* A wrongly executed skipped word changes the path witness. */
    .rept (PBW_JOIN_SLOT-PBW_NEAR_SLOT)/4
    ori   $v0,$v0,0x8000
    .endr
    xori  $v0,$v0,PBW_SUFFIX_TAG
    .org 1b+PBW_GROUP_BYTES
    .endr
    .org pbw_image+PBW_IMAGE_BYTES

pbw_routes:
    nop
    beq   $a0,$zero,.+PBW_FAR_SLOT-PBW_BRANCH_SLOT
    beq   $zero,$zero,.+PBW_NEAR_SLOT-PBW_BRANCH_SLOT
    beq   $zero,$zero,.+PBW_NEAR_SLOT-PBW_BRANCH_SLOT+4
    beq   $zero,$zero,.+PBW_NEAR_SLOT-PBW_BRANCH_SLOT+8
    beq   $zero,$zero,.+PBW_FAR_SLOT-PBW_BRANCH_SLOT
pbw_store:
    sw    $a0,0($a1)
pbw_leg:
    xori  $v0,$v0,PBW_TARGET_TAG
    b     .+4                    /* Patch the displacement to the fixed suffix. */
     sll  $v0,$v0,1
pbw_return:
    jr    $ra
     nop
