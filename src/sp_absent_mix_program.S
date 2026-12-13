#include "sp_absent_mix_layout.h"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.sp_absent_mix,"a",@progbits

    .macro body name, grouped
    .balign 32
    .globl \name, \name\()_end
\name:
    /* a0 is the DMEM plan and a1 enables self-prefill for cached code. */
    or    $t9,$ra,$zero
    beq   $a1,$zero,2f
     nop
    bal   1f
     nop
1:  addiu $t0,$ra,\name-1b
    addiu $t1,$t0,\name\()_end-\name
3:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,3b
     nop
    sync
2:  lw    $a1,MIX_READ_ADDR($a0)
    lw    $a2,MIX_WRITE_ADDR($a0)
    lw    $a3,MIX_MODE_ADDR($a0)
    lw    $t1,MIX_ROUNDS($a0)
    lw    $t2,MIX_MODE_WORD($a0)
    lui   $t0,0xa430
    lw    $v1,MIX_MI_SET($a0)
    lw    $t5,MIX_MI_CLEAR($a0)
    or    $v0,$zero,$zero
    mfc0  $t6,$9
    nop
    nop
4:
    .if \grouped
    lw    $t3,MIX_STACK_READ($a0)
    sw    $t3,MIX_STACK_WRITE($a0)
    sw    $t1,4($a2)
    lw    $t4,0($a1)
    sw    $t3,0($a2)
    sw    $t4,0($a2)
    .else
    lw    $t3,MIX_STACK_READ($a0)
    sw    $t1,4($a2)
    lw    $t4,0($a1)
    sw    $t3,MIX_STACK_WRITE($a0)
    sw    $t3,0($a2)
    sw    $t4,0($a2)
    .endif
    /* Match the established gated absent-register write. The sham
       uses the same gate and slot with an SP DMEM destination. */
    sw    $v1,0($t0)
    sync
    sw    $t2,0($a3)
    sync
    sw    $t5,0($t0)
    sync
    or    $v0,$v0,$t4
    addiu $t1,$t1,-1
    bne   $t1,$zero,4b
     nop
    mfc0  $t7,$9
    nop
    nop
    sync
    mfc0  $t8,$9
    nop
    nop
    sw    $t6,MIX_OPEN($a0)
    sw    $t7,MIX_CLOSE($a0)
    sw    $t8,MIX_ORDERED($a0)
    sw    $v0,MIX_VALUE($a0)
    jr    $t9
     nop
    .org \name + 0x100
\name\()_end:
    .endm

    body accu_sp_mix_interleaved,0
    body accu_sp_mix_grouped,1
