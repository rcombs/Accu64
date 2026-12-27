#include "sp_redirect_store_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_redirect_store,"a",@progbits
    .balign 32

    /* The sampler owns t0, t1, a2 and all saved registers. Return an
       accumulated value and target marker through v0. Each route
       executes the same number of instructions in both layouts. */
    .macro srtd_leg group, tag
    .space 16,0                /* Four slots for follower, consumer and gap. */
    sll   $v0,$v0,1
    xor   $v0,$v0,$t3
    b     \group
     xori $v0,$v0,\tag
    .endm

    .macro srtd_image name, groups
    .globl \name,\name\()_group
\name:
    move  $v0,$zero
    .space 28,0
\name\()_group:
    .rept \groups
1:
    .space SRTD_PRE_SLOT,0
    or    $zero,$a0,$a1        /* Pre-branch store or sham. */
    nop                        /* Patched with the selected branch. */
     or   $zero,$a0,$a1        /* Delay-slot store or sham. */
    srtd_leg 2f,SRTD_NEAR_TAG
    .space SRTD_FAR_SLOT-SRTD_NEAR_SLOT-32,0
    srtd_leg 2f,SRTD_FAR_TAG
2:
    .if . - 1b != SRTD_GROUP_BYTES
    .error "SRTD group size"
    .endif
    .endr
    jr    $ra
     nop
    .org \name+SRTD_BODY_BYTES
    .endm

    srtd_image srtd_single,1
    srtd_image srtd_train,SRTD_TRAIN

    .globl srtd_branches,srtd_ops
srtd_branches:
    nop
    beq   $zero,$zero,.+8      /* Taken to the sequential successor. */
    beq   $a0,$zero,.+SRTD_FAR_SLOT-SRTD_BRANCH_SLOT   /* Ordinary not taken. */
    beq   $zero,$zero,.+SRTD_FAR_SLOT-SRTD_BRANCH_SLOT /* Taken across two lines. */
srtd_ops:
    sw    $a0,0($a1)
    or    $t2,$a0,$zero
    lw    $t2,0($a1)
    xor   $t3,$t2,$a0
