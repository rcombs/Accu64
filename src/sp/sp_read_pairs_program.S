#include "sp_narrow_load_layout.h"
#include "sp_read_pairs_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_read_pairs,"a",@progbits
    .balign 32

    /* Leave the sampler's $t0, $t1, $a2, and saved registers intact.
       VR4300 UM §3.2.2 and LW define the two aligned word operands.
       Delay both consumers, including in the one-NOP gap arm. */
    .macro srp_image name, groups
    .globl \name,\name\()_group
\name:
    ori   $t2,$zero,SRP_FIRST_SEED
    ori   $t3,$zero,SRP_SECOND_SEED
    move  $v0,$zero
\name\()_group:
    .rept \groups
    nop                         /* First LW or NOP. */
    nop                         /* Adjacent second LW or NOP. */
    nop                         /* Gapped second LW or NOP. */
    nop
    nop
    sll   $v0,$v0,1
    addu  $v0,$v0,$t2
    xor   $v0,$v0,$t3
    .endr
    .if . - \name\()_group != 4 * SRP_GROUP_WORDS * \groups
    .error "SRP1 group size"
    .endif
    mthi  $t2
    mtlo  $t3
    jr    $ra
     nop
    .org \name+SRP_BODY_BYTES
    .endm

    srp_image srp_single,1
    srp_image srp_train,SNL_ITERATIONS

    .globl srp_loads
srp_loads:
    lw    $t2,0($a1)
    lw    $t3,0($a1)
    lw    $t3,4($a1)
