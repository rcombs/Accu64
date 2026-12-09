#include "dcache_index_spacing.h"

    .set noreorder
    .section .rodata.accu_index_spacing_runner,"a",@progbits
    .balign INDEX_SPACING_I_LINE
    .globl accu_index_spacing_runner
    .type accu_index_spacing_runner,@object
accu_index_spacing_runner:
    /* a0 cache lines, a1 uncached trace, a2 warmed generated body.
       a3 packs the dirty count and the ordered-read flag.
       Use registers only until invalidation is checked. */
    andi    $t6,$a3,0xff
    andi    $a3,$a3,INDEX_SPACING_READ_FLAG
    beqz    $a3,select_order
     lui    $t0,0x2000
    addiu   $a3,$a0,INDEX_SPACING_READ_OFFSET-INDEX_SPACING_DATA_OFFSET
    or      $a3,$a3,$t0
select_order:
    /* Finish generated-code fills before priming the measured D-cache lines.
       The rest of the runner uses disjoint I-cache indices. */
    addiu   $t0,$a0,INDEX_SPACING_CODE_OFFSET-INDEX_SPACING_DATA_OFFSET
    addiu   $t1,$t0,(INDEX_SPACING_CODE_BYTES-1) & -INDEX_SPACING_I_LINE
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,INDEX_SPACING_I_LINE

    li      $t1,INDEX_SPACING_LINES
    subu    $t6,$t1,$t6
    move    $t0,$a0
    move    $t1,$zero
    move    $t9,$zero
    lui     $t8,0x2000
prime:
    cache   0x01,0($t0)
    sync
    lw      $t2,0($t0)
    ori     $t3,$t1,INDEX_SPACING_INITIAL
    xor     $t2,$t2,$t3
    or      $t9,$t9,$t2
    sltiu   $t2,$t1,INDEX_SPACING_LINES
    beqz    $t2,check_prime
     nop
    sltu    $t2,$t1,$t6
    bnez    $t2,check_prime
     nop
    ori     $t3,$t1,INDEX_SPACING_DIRTY
    sw      $t3,0($t0)
check_prime:
    lw      $t2,0($t0)
    xor     $t2,$t2,$t3
    or      $t9,$t9,$t2
    or      $t3,$t0,$t8
    lw      $t2,0($t3)
    ori     $t3,$t1,INDEX_SPACING_INITIAL
    xor     $t2,$t2,$t3
    or      $t9,$t9,$t2
    addiu   $t1,$t1,1
    sltiu   $t2,$t1,INDEX_SPACING_LINES+1
    bnez    $t2,prime
     addiu  $t0,$t0,INDEX_SPACING_LINE_BYTES
    sw      $t9,IX_PRIME_ERRORS($a1)

    li      $t0,ACCU_SCRATCH_BASE+ACCU_INDEX_SPACING_RUNNER_OFFSET
    addiu   $t1,$t0,timed_end-accu_index_spacing_runner
    addiu   $t0,$t0,issue_gate-accu_index_spacing_runner
2:  cache   0x14,0($t0)
    bne     $t0,$t1,2b
     addiu  $t0,$t0,INDEX_SPACING_I_LINE
    lui     $t0,0xa440
    mfc0    $t3,$9
    lw      $t1,16($t0)
    li      $t7,2000000
    move    $t2,$t3
edge:
    mfc0    $v0,$9
    lw      $t4,16($t0)
    mfc0    $t5,$9
    andi    $t8,$t4,0x3fe
    bne     $t8,INDEX_SPACING_BEAM,next_edge
     andi   $t8,$t1,0x3fe
    beq     $t8,INDEX_SPACING_BEAM-2,edge_found
     nop
next_edge:
    subu    $t8,$t5,$t3
    sltu    $t8,$t8,$t7
    move    $t1,$t4
    bnez    $t8,edge
     move   $t2,$v0
    jr      $ra
     li     $v0,1
edge_found:
    /* The lower timestamp is taken before the last old-line read. */
    sw      $t2,IX_EDGE_BEFORE($a1)
    sw      $t5,IX_EDGE_AFTER($a1)
    sw      $t1,IX_LINE_BEFORE($a1)
    sw      $t4,IX_LINE_AFTER($a1)
    sync
    b       issue_gate
     nop

    .balign INDEX_SPACING_I_LINE
issue_gate:
    mfc0    $t1,$9
    subu    $t2,$t1,$t5
    sltiu   $t2,$t2,INDEX_SPACING_ISSUE_AGE
    bnez    $t2,issue_gate
     nop
    mfc0    $t7,$9
    jalr    $v1,$a2
     nop
    mfc0    $t8,$9

    /* Hold the ordered-access phase against the same VI edge, and
       record the actual dwell since the end of the CACHE burst. */
order_gate:
    mfc0    $t1,$9
    subu    $t2,$t1,$t5
    sltiu   $t2,$t2,INDEX_SPACING_ORDER_AGE
    bnez    $t2,order_gate
     nop
    beqz    $a3,order_sync
     nop
    mfc0    $t1,$9
    lw      $t4,0($a3)
    or      $t4,$t4,$zero
    mfc0    $t2,$9
    b       finish
     nop
order_sync:
    mfc0    $t1,$9
    sync
    or      $t4,$zero,$zero
    mfc0    $t2,$9
    b       finish
     nop
finish:
    sync
    mfc0    $t3,$9
    lw      $t5,16($t0)
    sw      $t7,IX_ISSUE_BEGIN($a1)
    sw      $t8,IX_ISSUE_END($a1)
    sw      $t1,IX_ORDER_BEGIN($a1)
    sw      $t2,IX_ORDER_END($a1)
    sw      $t3,IX_SYNC_END($a1)
    sw      $t4,IX_ORDER_VALUE($a1)
    sw      $t5,IX_LINE_END($a1)
    .balign INDEX_SPACING_I_LINE
timed_end:
    /* A clean guard line is also primed, but the timed code never
       visits it. Its retained value controls the invalidation check. */
    move    $t0,$a0
    lui     $t8,0x2000
    move    $t1,$zero
    move    $t7,$zero
    move    $t9,$zero
verify:
    or      $t3,$t0,$t8
    lw      $t2,0($t3)
    sltu    $t4,$t1,$t6
    sltiu   $t5,$t1,INDEX_SPACING_LINES
    beqz    $t5,verify_initial
     nop
    beqz    $t4,verify_dirty
     nop
verify_initial:
    b       verify_backing
     ori    $t4,$t1,INDEX_SPACING_INITIAL
verify_dirty:
    ori     $t4,$t1,INDEX_SPACING_DIRTY
verify_backing:
    xor     $t2,$t2,$t4
    or      $t7,$t7,$t2
    ori     $t2,$t1,INDEX_SPACING_REFILL
    sw      $t2,0($t3)
    sync
    lw      $t4,0($t0)
    bnez    $t5,verify_cache
     nop
    ori     $t2,$t1,INDEX_SPACING_INITIAL
verify_cache:
    xor     $t4,$t4,$t2
    or      $t9,$t9,$t4
    addiu   $t1,$t1,1
    sltiu   $t2,$t1,INDEX_SPACING_LINES+1
    bnez    $t2,verify
     addiu  $t0,$t0,INDEX_SPACING_LINE_BYTES
    sw      $t7,IX_WRITEBACK_ERRORS($a1)
    sw      $t9,IX_INVALID_ERRORS($a1)
    jr      $ra
     move   $v0,$zero
    /* .org fails if the position-independent program exceeds its view. */
    .org accu_index_spacing_runner + INDEX_SPACING_RUNNER_BYTES
    .size accu_index_spacing_runner,.-accu_index_spacing_runner
