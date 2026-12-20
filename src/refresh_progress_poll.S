#include "refresh_progress_layout.h"

    .set noreorder
    .set noat
    .section .rodata.refresh_progress_poll,"a",@progbits
    .balign 32

    /* a0 fixed trace, a1 edge target, a2 total timeout, a3 no-edge timeout.
       Reproduce the two observers' MMIO and Count order. The pre/after
       observer also keeps its per-poll bookkeeping writes. Both record
       an edge with the same three stores. No stack or calls in either loop. */
    .macro observer name, pre
    .globl \name
    .type \name,@object
\name:
    lw      $t7,RP_START($a0)
0:
    mfc0    $t0,$9
    subu    $v0,$t0,$t7
    bltz    $v0,0b
     nop
    lui     $t9,0xa470
    lw      $t1,16($t9)
    sw      $t0,RP_START($a0)
    sw      $t1,RP_INITIAL($a0)
    move    $t2,$t1
    .if \pre
    .globl accu_refresh_progress_pre_init
accu_refresh_progress_pre_init:
    .endif
    move    $t4,$zero
    move    $t5,$zero
    move    $t6,$zero
    move    $t7,$zero
    addiu   $t8,$a0,RP_EDGES
1:
    .if \pre
    .globl accu_refresh_progress_pre_count
accu_refresh_progress_pre_count:
    mfc0    $t4,$9
    subu    $t4,$t4,$t0
    .endif
    lw      $t1,16($t9)
    mfc0    $t3,$9
    subu    $t3,$t3,$t0
    .if \pre
    .globl accu_refresh_progress_pre_elapsed
accu_refresh_progress_pre_elapsed:
    sw      $t3,RP_ELAPSED($a0)
    .endif
    xor     $v0,$t1,$t2
    sll     $v0,$v0,15      /* BANK is bit 16. */
    bgez    $v0,2f
     nop
    sw      $t5,0($t8)
    sw      $t3,4($t8)
    sw      $t1,8($t8)
    addiu   $t8,$t8,RP_EDGE_BYTES
    addiu   $t7,$t7,1
    move    $t2,$t1
    move    $t6,$t3
2:
    .if \pre
    .globl accu_refresh_progress_pre_last
accu_refresh_progress_pre_last:
    sw      $t1,RP_LAST($a0)
    .endif
    /* For post-only polling, the preceding poll's trailing Count is a
       lower bound for this poll. Retain it for the next transition. */
    move    $t5,$t4
    .if !\pre
    move    $t4,$t3
    .endif
    beq     $t7,$a1,3f
     move   $v1,$zero
    subu    $v0,$t3,$t6
    sltu    $v0,$a3,$v0
    bnez    $v0,3f
     li     $v1,1
    sltu    $v0,$a2,$t3
    beqz    $v0,1b
     li     $v1,2
3:
    sw      $t1,RP_LAST($a0)
    sw      $t3,RP_ELAPSED($a0)
    sw      $t7,RP_COUNT($a0)
    sw      $v1,RP_STOP($a0)
    sw      $t6,RP_LAST_EDGE($a0)
    jr      $ra
     sw     $t5,RP_LAST_LO($a0)
    .org \name + RP_CODE_BYTES
    .size \name,.-\name
    .endm

    observer accu_refresh_progress_pre,1
    observer accu_refresh_progress_post,0

    /* Slot replacements for the copied bracketed body. The trailing
       Count from two polls back bounds an edge even if it arrived
       just after the last poll's RI read. Seed that pipeline at zero. */
    .globl accu_refresh_progress_no_pre_count
accu_refresh_progress_no_pre_count:
    move    $t3,$zero
    nop
    move    $t4,$t3

    .section .rodata.refresh_vertical_poll,"a",@progbits
    .balign 32
    observer accu_refresh_vertical_poll,0

#include "ri_refresh_field_program.inc"
