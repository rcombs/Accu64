#include "sp_row_observer_layout.h"

    .section .rodata.sp_imem_fetch_alignment,"a",@progbits
    .set push
    .set noreorder
    .set noat

    /* These are position-independent RSP images. Changing the entry by
       one word preserves the instruction bytes and relative branches.
       SGI RSP Programmer's Guide, Table 4-1, DMA_READ_LENGTH and DMA_BUSY. */
    .macro ifg_worker name, style
    .balign 16
    .globl \name, \name\()_offer, \name\()_poll, \name\()_loop, \name\()_end
\name:
    lw      $t0,SOC_IN_DRAM($zero)
    lw      $t1,SOC_IN_LOCAL($zero)
    lw      $t2,SOC_IN_LENGTH($zero)
    ori     $t3,$zero,SOC_MAX_POLLS
    move    $t4,$zero
    mtc0    $t1,$0
    mtc0    $t0,$1
\name\()_offer:
    mtc0    $t2,$2
    /* The initial path always traverses five scalar slots. Adjusting the
       loop-back target selects only subsequent padding. */
    .rept 5
    nop
    .endr
\name\()_poll:
    mfc0    $t5,$6
    .if \style == 2
    addiu   $t4,$t4,1
    addiu   $t3,$t3,-1
    beqz    $t5,.Ldone\@
     nop
    .else
    beqz    $t5,.Ldone\@
     addiu  $t4,$t4,1
    addiu   $t3,$t3,-1
    .if \style == 1
    nop
    .endif
    .endif
\name\()_loop:
    bnez    $t3,\name\()_poll
     nop
    b       .Lbreak\@
     move   $t6,$zero
.Ldone\@:
    .if \style == 1
    /* Match the moved schedule's drain path as well as each busy visit. */
    addiu   $t3,$t3,-1
    nop
    .endif
    ori     $t6,$zero,SOC_DONE
.Lbreak\@:
    sw      $t4,SOC_OUT_POLLS($zero)
    sw      $t6,SOC_OUT_DONE($zero)
    break   0
     nop
\name\()_end:
    .endm

    ifg_worker accu_ifg_core, 0
    ifg_worker accu_ifg_late, 1
    ifg_worker accu_ifg_early, 2
    .set pop
