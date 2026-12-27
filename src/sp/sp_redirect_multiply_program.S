#include "sp_redirect_multiply_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_redirect_multiply,"a",@progbits
    .balign 32

    /* The sampler owns t0, t1, a2 and the saved registers. Use the
       SRTD branch PCs and keep both successor legs line-aligned. The
       branch delay slot updates only the route marker. VR4300 UM
       ch. 16 BEQ, MULTU, MFLO and MFHI define the executed slots and
       product. The check tail spaces all subsequent HI/LO writers. */
    .macro srm_leg join,tag
    addu  $zero,$t2,$t3          /* MULTU or matched ALU. */
    move  $t6,$t4                /* MFLO or equivalent register value. */
    xor   $t7,$t4,$a0            /* Independent or immediate consumer. */
    move  $t9,$t5                /* MFHI or equivalent register value. */
    xor   $t8,$t6,$t4
    or    $a3,$a3,$t8
    b     \join
     xori $v0,$v0,\tag
    .endm

    .macro srm_image name,groups
    .globl \name,\name\()_group
\name:
    li    $t2,STP_OP_A
    li    $t3,STP_OP_B
    li    $t4,STP_PRODUCT_LO
    li    $t5,STP_PRODUCT_HI
    xor   $v1,$t4,$a0
    move  $a3,$zero
    move  $v0,$zero
    .org \name+SRM_PREFIX_BYTES
\name\()_group:
    .rept \groups
1:
    .space SRTD_PRE_SLOT,0
    or    $zero,$a0,$a1         /* IMEM SW or ALU sham. */
    nop                         /* Patched with a SRTD route. */
     addiu $v0,$v0,1
    srm_leg 2f,SRTD_NEAR_TAG
    .space SRTD_FAR_SLOT-SRTD_NEAR_SLOT-32,0
    srm_leg 2f,SRTD_FAR_TAG
    .space SRM_TAIL_SLOT-SRTD_FAR_SLOT-32,0
2:
    xor   $t8,$t9,$t5
    or    $a3,$a3,$t8
    xor   $t8,$t7,$v1
    or    $a3,$a3,$t8
    sll   $v0,$v0,1
    nop
    nop
    nop
    .if . - 1b != SRM_GROUP_BYTES
    .error "SRM1 group size"
    .endif
    .endr
    mthi  $t2                   /* Retain the final operands for stp_call. */
    mtlo  $t3
    sltu  $a3,$zero,$a3
    sll   $a3,$a3,31
    or    $v0,$v0,$a3
    jr    $ra
     nop
    .org \name+SRM_BODY_BYTES
    .endm

    srm_image srm_single,1
    srm_image srm_train,SRM_TRAIN

    .globl srm_multiply,srm_consume
srm_multiply:
    multu $t2,$t3
    mflo  $t6
    mfhi  $t9
srm_consume:
    xor   $t7,$t6,$a0
