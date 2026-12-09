#include "ifetch_layout.h"

    /* Keep the wrapper and its Count body within one group. The linker must
       honor the section alignment, and .org rejects an oversized body. */
    .macro accu_ifetch_wrapper
    .balign IFETCH_CODE_ALIGN
.Lifetch_block:
    .space IFETCH_TARGET_BYTES
    .endm

    .macro accu_ifetch_wrapper_end
    .org .Lifetch_block + IFETCH_CODE_ALIGN
    .endm

    /* Warm the fixed Count/JALR body and its continuation. Both target
       neighbors, including the last slot's return delay word, stay hot. */
    .macro accu_ifetch_prime body=accu_ifetch_count_start
    lui   $t3,%hi(\body)
    addiu $t3,$t3,%lo(\body)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    cache 0x10,-32($a0)
    cache 0x14,-32($a0)
    cache 0x10,32($a0)
    cache 0x14,32($a0)
    cache 0x10,0($a0)
    bnez  $a2,.Lmeasure\@
     nop
    cache 0x14,0($a0)
.Lmeasure\@:
    sync
    .endm

    .macro accu_ifetch_count_body
    mfc0  $t0,$9
    nop
    nop
    jalr  $t2,$a1         /* The generated target returns through $t2. */
     nop
    mfc0  $t1,$9
    nop
    nop
    sw    $t0,0($a3)
    sw    $t1,4($a3)
    sw    $v0,8($a3)
    jr    $ra
     nop
    .endm
