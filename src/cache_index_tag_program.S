#include "cache_index_tag_layout.h"

    .set push
    .set noreorder
    .section .rodata.cache_index_tag,"a",@progbits
    .balign 32
    .globl cst_body,cst_wrapper,cst_operations
cst_body:
    mfc0   $t0,$9
    .org cst_body + CST_OPCODE
1:  or     $t2,$a0,$zero       /* Same index operand and PC as CACHE. */
    bne    $a0,$a1,1b
     addu  $a0,$a0,$a2
    mfc0   $t1,$9
    nop
    nop
    nop
    sw     $t0,CST_OPEN($a3)
    sw     $t1,CST_CLOSE($a3)
    jr     $ra
     sw    $a0,CST_CURSOR($a3)
    .org cst_body + CST_CODE_BYTES

    /* Called from the uncached RDRAM alias. Nothing can displace the
       two warmed lines between this fill and the cached entry. */
    .balign 32
cst_wrapper:
    move   $a3,$a0
    lw     $t9,CST_ENTRY($a3)
    lw     $a0,CST_FIRST($a3)
    lw     $a1,CST_LAST($a3)
    lw     $a2,CST_STEP($a3)
    srl    $t0,$t9,29
    andi   $t0,$t0,1
    bnez   $t0,2f
     nop
    cache  0x14,0($t9)
    cache  0x14,32($t9)
2:  jr     $t9
     nop
    .org cst_wrapper + CST_WRAPPER_BYTES

cst_operations:
    or     $t2,$a0,$zero
    cache  0x08,0($a0)
    cache  0x00,0($a0)
    or     $t2,$a0,$zero
    cache  0x09,0($a0)
    cache  0x01,0($a0)
    .set pop
