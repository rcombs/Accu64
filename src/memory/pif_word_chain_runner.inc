#include "pif_word_chain_layout.h"

    .section .rodata.accu64.after_scopes.final.184.pif_word_chain,"a",@progbits
    .balign 32
    .globl pch_image,pch_end,pch_entry,pch_pairs,pch_close,pch_gate,pch_open,pch_ops
pch_image:
    prr_setup pch_image,pch_end,.Lpch_restore
.Lpch_gap:
    bnez    $a3,.Lpch_gap
     addiu  $a3,$a3,-1
pch_gate:
    b       1f
     nop
1:  nop
pch_open:
    prr_taps $t7,$t8,$t9

    /* The build-time template reserves nine issue slots. C selects
       LW/use or ALU/use for each pair and moves one independent
       instruction without changing the opening or closing PC. */
pch_pairs:
    .rept 2*PCH_WORDS+1
    nop
    .endr
pch_close:
    prr_taps $a1,$a2,$at
    prr_save PRR_ANCHOR_OPEN,$t0,$t1,$t2
    prr_save PRR_ANCHOR_CLOSE,$t4,$t5,$t6
    prr_save PRR_OPEN,$t7,$t8,$t9
    prr_save PRR_CLOSE,$a1,$a2,$at
    sw      $t3,PRR_ANCHOR_VALUE($a0)

    /* Preserve a zero/nonzero witness for every load and use. Never
       put the contents of the locked ROM aperture into the packet. */
    .macro pch_witness offset,reg
    sltu    \reg,$zero,\reg
    sw      \reg,\offset($a0)
    .endm
    pch_witness PCH_VALUES,$v0
    pch_witness PCH_VALUES+4,$v1
    pch_witness PCH_VALUES+8,$s6
    pch_witness PCH_VALUES+12,$s7
    pch_witness PCH_USES,$s5
    pch_witness PCH_USES+4,$a3
    pch_witness PCH_USES+8,$gp
    pch_witness PCH_USES+12,$s8
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PCH_POST_STATUS($a0)
    sw      $t1,PCH_POST_MI($a0)
    sw      $t2,PCH_POST_COUNT($a0)
    ori     $t0,$zero,1
    sw      $t0,PCH_DONE($a0)
.Lpch_restore:
    sw      $s0,PRR_PRE_STATUS($a0)
    sw      $s1,PRR_PRE_MI($a0)
    sw      $s2,PRR_QUIET_START($a0)
    prr_restore_registers
    daddiu  $sp,$sp,48
    ld      $s6,0($sp)
    ld      $s7,8($sp)
    ld      $gp,16($sp)
    ld      $s8,24($sp)
    jr      $ra
     daddiu $sp,$sp,32

    /* Extra saved registers are parked before entering the shared
       warm-up. The hot path never touches the stack. */
pch_entry:
    daddiu  $sp,$sp,-32
    sd      $s6,0($sp)
    sd      $s7,8($sp)
    sd      $gp,16($sp)
    sd      $s8,24($sp)
    b       pch_image
     nop
    .balign 32
pch_end:

pch_ops:
    .macro pch_pair result,used
    lw      \result,0($a1)
    lw      \result,0($a2)
    or      \result,$zero,$zero
    andi    \used,\result,0xffff
    .endm
    pch_pair $v0,$s5
    pch_pair $v1,$a3
    pch_pair $s6,$gp
    pch_pair $s7,$s8
    or      $s3,$s3,$zero
