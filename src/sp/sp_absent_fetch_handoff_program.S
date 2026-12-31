#include "sp_absent_mix_layout.h"
#include "sp_ram_turnaround_layout.h"
#include "rdram_fixtures.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.sp_absent_mix,"a",@progbits
    .balign 32
    .globl mix_fetch_caller, mix_fetch_body, mix_fetch_branch, mix_fetch_store
    .globl mix_fetch_seq, mix_fetch_jump, mix_fetch_tail, mix_fetch_end, mix_fetch_sham

    .macro stamp first,second,third
    mfc0  \first,$9
    nop
    nop
    mfc0  \second,$9
    nop
    nop
    mfc0  \third,$9
    .endm

    .macro fetch_caller entry,train=0,ri_prefix=0,supply=0,span=MIX_FETCH_CALLER_BYTES
    .balign 32
\entry:
    /* a0 is the fixed live record, a1 the body entry, a2 the guarded
       DPC origin and a3 its requested CPU/RCP phase and Count half. */
    sw    $ra,MIX_FETCH_RA($a0)
    .if \ri_prefix
    sw    $s0,MIX_RI_PREFIX_SAVED($a0)
    .endif
    lui   $t0,%hi(MIX_GATE_LAUNCH)
    addiu $t1,$t0,\span
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    /* Only warm the body when its entry is a cached alias. */
    srl   $t0,$a1,29
    addiu $t0,$t0,-4
    bnez  $t0,2f
     or   $t0,$a1,$zero
    addiu $t1,$t0,MIX_GATE_CODE_BYTES
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    .if \supply
    lw    $t4,MIX_SUPPLY_COLD($a0)
    beqz  $t4,2f
     nop
    cache 0x10,MIX_SUPPLY_NEXT_LINE($a1)
    .endif
2:  sync
    sru_refresh_poll
    beqz  $v1,9f
     nop
    sw    $v0,MIX_FETCH_EDGE($a0)
    sw    $t7,MIX_FETCH_EDGE+4($a0)
    lw    $t4,16($t9)
    sw    $t4,MIX_FETCH_EDGE+8($a0)
    addiu $t8,$t7,384
    lw    $v0,MIX_FETCH_TARGET($a0)
    lw    $v1,MIX_FETCH_COMMAND($a0)
    lw    $t1,MIX_FETCH_SET($a0)
    lw    $t2,MIX_FETCH_CLEAR($a0)
    lui   $t0,0xa430
1:  mfc0  $t7,$9
    subu  $t7,$t7,$t8
    bltz  $t7,1b
     nop
    lui   $t9,%hi(MIX_GATE_LAUNCH)
    ori   $t9,$t9,.Lphase\@-\entry+20
    accu_count_phase_jump $a2
    .balign 32
.Lphase\@:
    .rept 5
    nop
    .endr
    nop
    nop
    b     .Lopen\@
     nop
.Lopen\@:
    stamp $t3,$t4,$t5
    jalr  $a1
     nop
    stamp $t6,$t7,$a3

    /* No sample store precedes the trailing SYNC or the fixed local
       read. The load is consumed before the return tap. */
    sync
    mfc0  $a1,$9
    nop
    nop
    lw    $t0,MIX_FETCH_READ($a0)
    mfc0  $a2,$9
    lw    $t1,0($t0)
    or    $t1,$t1,$zero
    mfc0  $v1,$9

    sw    $t3,MIX_FETCH_STAMP($a0)
    sw    $t4,MIX_FETCH_STAMP+4($a0)
    sw    $t5,MIX_FETCH_STAMP+8($a0)
    sw    $t6,MIX_FETCH_STAMP+12($a0)
    sw    $t7,MIX_FETCH_STAMP+16($a0)
    sw    $a3,MIX_FETCH_STAMP+20($a0)
    sw    $t8,MIX_FETCH_INNER($a0)
    sw    $t9,MIX_FETCH_INNER+4($a0)
    sw    $a1,MIX_FETCH_ORDERED($a0)
    sw    $a2,MIX_FETCH_LOADED($a0)
    sw    $v1,MIX_FETCH_RETURNED($a0)
    sw    $t1,MIX_FETCH_VALUE($a0)
    .if \train
    sw    $v0,MIX_TRAIN_READBACK($a0)
    sw    $t2,MIX_TRAIN_ALU_RESULT($a0)
    .endif
    .if \ri_prefix
    sw    $s0,MIX_RI_PREFIX_PRIME($a0)
    .endif
9:
    .if \ri_prefix
    lw    $s0,MIX_RI_PREFIX_SAVED($a0)
    .endif
    lw    $ra,MIX_FETCH_RA($a0)
    jr    $ra
     nop
    .org \entry+\span
    .endm

    fetch_caller mix_fetch_caller

    .balign 32
mix_fetch_body:
    mfc0  $t8,$9
    sw    $t1,0($t0)         /* SAM1 MI upper-mode set. */
    sync
mix_fetch_branch:
    b     mix_fetch_jump
mix_fetch_store:
     sw   $v1,0($v0)
mix_fetch_seq:
    sync
    sw    $t2,0($t0)         /* The identical MI gate clear. */
    sync
mix_fetch_tail:
    mfc0  $t9,$9
    jr    $ra
     nop

    /* The redirect target has the same offset within its I-cache
       line as the fall-through. Both execute the same suffix. */
    .org mix_fetch_body+0x54
mix_fetch_jump:
    sync
    sw    $t2,0($t0)
    sync
    mfc0  $t9,$9
    jr    $ra
     nop
    .org mix_fetch_body+MIX_GATE_CODE_BYTES
mix_fetch_end:

mix_fetch_sham:
    or    $zero,$v1,$zero

    .globl mix_train_caller, mix_train_body, mix_train_branch
    .globl mix_train_seq, mix_train_jump, mix_train_ops
    fetch_caller mix_train_caller,1

    .balign 32
mix_train_body:
    mfc0 $t8,$9
    lui  $t0,0xa400
mix_train_branch:
    b    mix_train_jump
     nop
mix_train_seq:
    .org mix_train_body+0x50
mix_train_jump:
    .org mix_train_body+MIX_GATE_CODE_BYTES

mix_train_ops:
    sw   $v1,MIX_TRAIN_SEED($t0)
    lw   $v0,0($v0)
    sw   $v1,MIX_TRAIN_FIRST($t0)
    sw   $v1,MIX_TRAIN_SECOND($t0)
    xor  $t2,$t1,$v1
    xor  $t2,$v0,$v1
    mfc0 $t9,$9
    jr   $ra
     nop

    .globl mix_ri_prefix_caller, mix_ri_prefix_body, mix_ri_prefix_slots, mix_ri_prefix_ops
    fetch_caller mix_ri_prefix_caller,1,1

    .balign 32
mix_ri_prefix_body:
    mfc0 $t8,$9
    lui  $a1,%hi(SRT_TAIL_FIRST)
    addiu $a1,$a1,%lo(SRT_TAIL_FIRST)
    lui  $a2,%hi(SRT_TAIL_LAST)
    addiu $a2,$a2,%lo(SRT_TAIL_LAST)
    lw   $s0,8($v0)           /* Mapped +12, in the loaded word's row. */
    or   $s0,$s0,$zero
mix_ri_prefix_slots:
    .org mix_ri_prefix_body+MIX_GATE_CODE_BYTES

mix_ri_prefix_ops:
    sw   $v1,0($t2)
    lw   $v0,0($v0)
    sw   $a1,0($t1)
    sw   $a2,0($t1)
    or   $t2,$t2,$zero
    or   $t2,$v0,$zero
    mfc0 $t9,$9
    jr   $ra
     nop

    .globl mix_supply_caller, mix_supply_body, mix_supply_ops
    fetch_caller mix_supply_caller,1,1,1,MIX_SUPPLY_CALLER_BYTES

    .balign 32
mix_supply_body:
    mfc0 $t8,$9
    lui  $t0,%hi(SRT_DATA)
    addiu $t0,$t0,%lo(SRT_DATA)
    lw   $s0,12($t0)
    or   $s0,$s0,$zero

    /* The ordinary arm has only straight-line ALU slots between the
       row primer and the demand. The demand ends the hot cache line. */
    .org mix_supply_body+MIX_SUPPLY_LW_PC-4
    nop
    lw   $v0,0($v0)
    .org mix_supply_body+0x70
.Lsupply_wrong_branch:
    or   $t2,$zero,$zero
    mfc0 $t9,$9
    jr   $ra
     nop
    .org mix_supply_body+MIX_GATE_CODE_BYTES

mix_supply_ops:
    sw   $v1,0($t0)
    or   $t2,$t1,$zero
    or   $t2,$v0,$zero
    /* The C image builder copies these branches to +0x40. */
    bne  $t1,$t1,(. + 0x30)
    bne  $v0,$t1,(. + 0x30)
    mfc0 $t9,$9
    jr   $ra
     nop
