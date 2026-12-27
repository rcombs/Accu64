#include "sp_store_read_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_store_read,"a",@progbits
    .balign 32

    /* Preserve the SCT1 sampler's opening taps and all saved registers.
       VR4300 UM ch. 16 LW, SW and MULTU define aligned words and the
       32-bit unsigned product. Keep more than two instructions after
       MFHI before the next writer of HI/LO. */
    .macro sri_image name,groups
    .globl \name,\name\()_operands,\name\()_group
\name:
    li    $t2,SRI_SEED_A
    li    $t3,SRI_SEED_B
    li    $t4,SRI_STORE_A
    li    $t5,SRI_STORE_B
\name\()_operands:
    lui   $t8,0
    ori   $t8,$t8,0
    lui   $t9,0
    ori   $t9,$t9,0
    xor   $a0,$t9,$t4
    nop
    nop
    move  $v0,$zero
\name\()_group:
    .rept \groups
    nop                         /* First SW. */
    ori   $zero,$zero,1
    nop                         /* Second SW. */
    ori   $zero,$zero,2
    ori   $zero,$zero,3
    nop                         /* First LW. */
    nop                         /* Adjacent second LW. */
    xor   $a3,$t9,$t4            /* Immediate consumer or MULTU. */
    nop                         /* MFLO. */
    nop                         /* Product low SW. */
    nop                         /* MFHI. */
    nop                         /* Product high SW. */
    xor   $v1,$t2,$t8
    or    $v0,$v0,$v1
    xor   $v1,$t3,$t9
    or    $v0,$v0,$v1
    xor   $v1,$a3,$a0            /* Scalar consumer witness. */
    or    $v0,$v0,$v1
    .endr
    .if . - \name\()_group != 4 * SRI_GROUP_WORDS * \groups
    .error "SRI1 group size"
    .endif
    mthi  $t2
    mtlo  $t3
    jr    $ra
     nop
    .org \name+SRI_BODY_BYTES
    .endm

    sri_image sri_single,1
    sri_image sri_train,SRI_TRAIN_GROUPS

    .globl sri_stores,sri_loads,sri_consume,sri_multiply
sri_stores:
    sw    $t4,0($a1)
    sw    $t5,4($a1)
sri_loads:
    lw    $t2,0($a1)
    lw    $t3,4($a1)
    lw    $t2,SRI_OLD_A_OFFSET($a1)
    lw    $t3,SRI_OLD_B_OFFSET($a1)
sri_consume:
    xor   $a3,$t3,$t4
sri_multiply:
    multu $t8,$t9
    mflo  $t6
    sw    $t6,SRI_PRODUCT_LO_OFFSET($a1)
    mfhi  $t7
    sw    $t7,SRI_PRODUCT_HI_OFFSET($a1)
    multu $t2,$t3
