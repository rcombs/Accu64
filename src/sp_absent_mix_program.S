#include "sp_absent_mix_layout.h"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.sp_absent_mix,"a",@progbits

    .macro body name, grouped, gate=0, local=0
    .balign 32
    .globl \name, \name\()_end
\name:
    /* a0 is the SP memory plan and a1 enables self-prefill for cached code. */
    or    $t9,$ra,$zero
    beq   $a1,$zero,2f
    .if \gate
     or   $v0,$zero,$zero
    .else
     nop
    .endif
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
    .if \gate
    lw    $t0,MIX_GATE_SET_ADDR($a0)
    .else
    lui   $t0,0xa430
    .endif
    lw    $v1,MIX_MI_SET($a0)
    lw    $t5,MIX_MI_CLEAR($a0)
    .if \gate
    lw    $t8,MIX_GATE_CLEAR_ADDR($a0)
    .else
    or    $v0,$zero,$zero
    .endif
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
    .if \local
    .globl accu_sp_mix_order_store, accu_sp_mix_order_load
accu_sp_mix_order_store:
    .endif
    sw    $t1,4($a2)
    .if \local
accu_sp_mix_order_load:
    .endif
    lw    $t4,0($a1)
    sw    $t3,MIX_STACK_WRITE($a0)
    sw    $t3,0($a2)
    sw    $t4,0($a2)
    .endif
    /* The gate comparison reuses these PCs and all three SYNC slots.
       Its no-store arm replaces only the two labeled instructions.
       VR4300 §16 SYNC defines the instruction as a NOP. */
    .if \local
    or    $zero,$v1,$zero
    .else
    .if \gate
    .globl accu_sp_mix_gate_set, accu_sp_mix_gate_clear
accu_sp_mix_gate_set:
    .endif
    sw    $v1,0($t0)
    .endif
    sync
    sw    $t2,0($a3)
    sync
    .if \local
    or    $zero,$t5,$zero
    .elseif \gate
accu_sp_mix_gate_clear:
    sw    $t5,0($t8)
    .else
    sw    $t5,0($t0)
    .endif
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
    body accu_sp_mix_gate,0,1
    .globl accu_sp_mix_gate_sham
accu_sp_mix_gate_sham:
    or    $zero,$v1,$zero
    or    $zero,$t5,$zero

    .balign 32
    .globl accu_sp_mix_gate_launch
accu_sp_mix_gate_launch:
    /* a0 is the DMEM plan, a1 selects the cached issuer, a2 is the
       copied body's entry, and a3 points to the uncached edge record. */
    lw    $t8,0($a3)
    lui   $t0,%hi(MIX_GATE_LAUNCH)
    addiu $t1,$t0,MIX_GATE_LAUNCH_BYTES
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    beq   $a1,$zero,3f
     or   $t0,$a2,$zero
    addiu $t1,$t0,MIX_GATE_CODE_BYTES
2:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,2b
     nop
3:  sync
    /* Acquire the same rising bank edge after both code images are
       resident. RI is observed only outside the Count interval. */
    lui   $t9,0xa470
    mfc0  $t1,$9
    lw    $t2,16($t9)
    addiu $t6,$t1,16000
4:  mfc0  $t3,$9
    lw    $t4,16($t9)
    mfc0  $t5,$9
    nor   $t7,$t2,$zero
    and   $t7,$t7,$t4
    sll   $t7,$t7,15
    bltz  $t7,5f
     subu $t7,$t5,$t6
    or    $t1,$t3,$zero
    bltz  $t7,4b
     or   $t2,$t4,$zero
    jr    $ra
     nop
5:  sw    $t1,MIX_GATE_EDGE_LO($a3)
    sw    $t5,MIX_GATE_EDGE_HI($a3)
    sw    $t4,MIX_GATE_BANK($a3)
    addu  $t1,$t5,$t8
    sync
6:  mfc0  $t0,$9
    subu  $t0,$t0,$t1
    bltz  $t0,6b
     nop
    jr    $a2
     or   $a1,$zero,$zero
    .org accu_sp_mix_gate_launch + MIX_GATE_LAUNCH_BYTES

    body accu_sp_mix_order,0,1,1

    .globl accu_sp_mix_order_sham
accu_sp_mix_order_sham:
    or    $zero,$t1,$zero
    or    $t4,$t5,$zero
