#include "dcache_dense_word_layout.h"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.108.dirty_allocation_cut,"a",@progbits
    .balign 32
    .globl dpb_tail,dpb_tail_end,dpb_gap,dpb_gap_return
    .globl dpb_prepare,dpb_prepare_return,dpb_clean,dpb_clean_return
    .globl dpb_end_only,dpb_end_first,dpb_end_second,dpb_exits,dpb_instructions

dpb_tail:
dpb_gap:
    /* The DPX1 backedge already has its original filled delay slot.
       Returning to the same successor PC adds two clocks. */
    .rept DPB_GAP_CLOCKS - 2
    nop
    .endr
dpb_gap_return:
    b       .
     nop

    /* The patched slot took t1, then a branch and its delay slot.
       Save the other triplet taps at +3 and +6 before any data access.
       Finish the line only after that cut so the original payload
       and dirty-displacement checker can verify the completed lines. */
    .macro dpb_terminal label,index,finish
\label:
    mfc0    $ra,$9
    nop
    nop
    mfc0    $s4,$9
    .if \finish
    sw      $a2,\index+4($a0)
    sw      $a2,\index+8($a0)
    sw      $a2,\index+12($a0)
    .endif
    .endm

    dpb_terminal dpb_end_only,0,0
.Lend_only_branch:
    b       .
     nop
    dpb_terminal dpb_end_first,0,1
.Lend_first_branch:
    b       .
     nop
    dpb_terminal dpb_end_second,16,1
.Lend_second_branch:
    b       .
     nop

    /* All donors follow the original preparation loop. Populate
       the selected donor with a cached read of its preseeded word.
       The other donors participate in the original dirty stores. */
dpb_prepare:
    lw      $t2,DPB_VICTIM_ADDR($s2)
    bne     $t0,$t2,1f
     nop
    lw      $t2,12($t0)
    or      $t2,$t2,$zero
    b       dpb_prepare_return
     sw     $t2,DPB_VICTIM_DATA($s2)
1:  sw      $t3,12($t0)
dpb_prepare_return:
    b       .
     addiu  $t0,$t0,16

    /* Record the clean tag and both dirty neighbors, then resume
       the unchanged primer and BANK history. */
dpb_clean:
    lw      $t0,DPB_VICTIM_ADDR($s2)
    mfc0    $t6,$28
    mfc0    $t7,$29
    .irp    offset,0,4,8
    cache   0x05,(\offset-4)*4($t0)
    nop
    nop
    mfc0    $t1,$28
    nop
    sw      $t1,DPB_VICTIM_TAGS+\offset($s2)
    .endr
    mtc0    $t6,$28
    mtc0    $t7,$29
    lui     $t0,0x2000
dpb_clean_return:
    b       .
     addu   $t0,$s0,$t0

dpb_tail_end:
dpb_exits:
    .word   (.Lend_only_branch-dpb_tail)/4
    .word   (.Lend_first_branch-dpb_tail)/4
    .word   (.Lend_second_branch-dpb_tail)/4
dpb_instructions:
    mfc0    $t1,$9
    addiu   $t1,$t0,DPB_IMAGE_BYTES
    lw      $s4,DPH_BYTES($s2)
    addiu   $a0,$a1,-16*DPX_LINES
    move    $k0,$s1
    lw      $t6,0($k0)
    .set pop
