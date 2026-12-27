#include "sp_local_read_write_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_local_read_write,"a",@progbits
    .balign 32

    /* The shared SCT1 caller supplies a1 and brackets entry and return.
       Every unrolled group has its own old and destination words so
       read-before-write starts with the same values on every trip. */
    .macro lrw_image name,groups
    .globl \name,\name\()_expect,\name\()_group
\name:
    li    $t8,LRW_OLD
    li    $t4,LRW_NEW
\name\()_expect:
    ori   $t7,$zero,LRW_SEED      /* Or the expected primary LW value. */
    lui   $t9,0
    ori   $t9,$t9,0              /* Expected prefix result or primer. */
    move  $v0,$zero
\name\()_group:
    .rept \groups
    ori   $t2,$zero,LRW_SEED
    ori   $t3,$zero,LRW_PREFIX_SEED
    nop                         /* Optional extra LW. */
    nop                         /* Primary LW. */
    nop                         /* Adjacent SW. */
    nop                         /* SW with one intervening slot. */
    xor   $t6,$t2,$t7
    or    $v0,$v0,$t6
    xor   $t6,$t3,$t9
    or    $v0,$v0,$t6
    addiu $a1,$a1,LRW_DATA_BYTES
    .endr
    .if . - \name\()_group != 4 * LRW_GROUP_WORDS * \groups
    .error "LRW1 group size"
    .endif
    mthi  $t2
    mtlo  $t3
    jr    $ra
     nop
    .org \name+LRW_BODY_BYTES
    .endm

    lrw_image lrw_single,1
    lrw_image lrw_train,LRW_TRAIN_GROUPS

    .globl lrw_reads,lrw_writes,lrw_use_old
lrw_reads:
    lw    $t3,LRW_PREFIX($a1)
    lw    $t2,LRW_PRIMARY($a1)
lrw_writes:
    sw    $t4,LRW_DEST($a1)     /* Distinct value. */
    sw    $t8,LRW_DEST($a1)     /* Same value as LW, independent. */
    sw    $t2,LRW_DEST($a1)     /* Consume the LW result. */
    sw    $t4,LRW_PRIMARY($a1)
    sw    $t8,LRW_PRIMARY($a1)
    sw    $t2,LRW_PRIMARY($a1)
lrw_use_old:
    move  $t7,$t8
