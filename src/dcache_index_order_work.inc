#include "../tests/dcache_index_order/layout.h"
#include "dcache_index_issue.inc"
#ifdef ACCU64_INDEX_RSP
#include "dcache_index_rsp_layout.h"
#endif

    .set noreorder
    .text
    .balign 32
    .globl index_order_work
    .ent index_order_work
index_order_work:
    /* a0 holds the uncached plan (KSEG0 line address plus dirty bit);
       a1 is the uncached trace. a2 holds uncached launch parameters.
       Keep stack and ordinary cached data out of this interval. */
    lw      $t0,CONF_BASE($a2)
    addiu   $t1,$t0,CACHE_BYTES
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,1b
     nop
    sync
    move    $t0,$a0
    addiu   $t1,$a0,INDICES * 4
    move    $t2,$zero
    move    $t8,$zero
    move    $t9,$zero
2:  lw      $t3,0($t0)
    andi    $t4,$t3,1
    subu    $t3,$t3,$t4
    lw      $t5,0($t3)
    li      $t6,INITIAL_WORD
    xor     $t7,$t5,$t6
    sltu    $t7,$zero,$t7
    addu    $t8,$t8,$t7
    beqz    $t4,3f
     nop
    li      $t6,DIRTY_TAG
    xor     $t6,$t6,$t2
    sw      $t6,0($t3)
3:  lui     $t4,0x2000
    or      $t4,$t3,$t4
    li      $t7,BACKING_TAG
    xor     $t7,$t7,$t2
    sw      $t7,0($t4)
    sync
    lw      $t5,0($t3)
    xor     $t5,$t5,$t6
    sltu    $t5,$zero,$t5
    addu    $t8,$t8,$t5
    lw      $t5,0($t4)
    xor     $t5,$t5,$t7
    sltu    $t5,$zero,$t5
    addu    $t9,$t9,$t5
    addiu   $t0,$t0,4
    bne     $t0,$t1,2b
     addiu  $t2,$t2,1
    sw      $t8,PRE_CACHE_ERRORS($a1)
    sw      $t9,PRE_BACK_ERRORS($a1)

    lw      $t0,CONF_BASE($a2)
    lw      $a3,CONF_READ($a2)
    lw      $t6,CONF_DELAY($a2)
#ifdef ACCU64_INDEX_ROWS
    lw      $t9,CONF_AGE($a2)
    mtlo    $t9                 /* Keep the dwell across the beam poll. */
#endif
    addiu   $t1,$t0,CACHE_BYTES
    la      $t7,order_sync
    beqz    $a3,4f
     nop
    la      $t7,order_read
4:  la      $t2,measure
    cache   0x14,0($t2)
    cache   0x14,32($t2)
    cache   0x14,64($t2)
    cache   0x14,96($t2)
    lw      $a2,CONF_LINE($a2)
    move    $t3,$a2
    move    $t4,$a2
    mfc0    $t2,$9
    bltz    $a2,edge_ready
     move   $t5,$t2
    lui     $t8,0xa440
    lw      $t3,16($t8)
    li      $t9,2000000
sample_edge:
    mfc0    $v1,$9
    lw      $t4,16($t8)
    andi    $v0,$t4,0x3fe
    bne     $v0,$a2,next_edge
     andi   $v0,$t3,0x3fe
    addiu   $v0,$v0,2
    beq     $v0,$a2,edge_ready
     nop
next_edge:
    subu    $v0,$v1,$t2
    sltu    $v0,$v0,$t9
    move    $t3,$t4
    bnez    $v0,sample_edge
     move   $t5,$v1
    jr      $ra
     li     $v0,1
edge_ready:
    mfc0    $t8,$9
#ifdef ACCU64_INDEX_RSP
    lui     $v0,0xa404
    ori     $t9,$zero,INDEX_RSP_RELEASE
    mfc0    $v1,$9
    sw      $t9,16($v0)
    sync
    mfc0    $t9,$9
    sw      $v1,AT_RSP_RELEASE_LO($a1)
    sw      $t9,AT_RSP_RELEASE_HI($a1)
#endif
    sw      $t5,AT_EDGE_LO($a1)
    sw      $t8,AT_EDGE_HI($a1)
    sw      $t3,AT_LINE_PREV($a1)
    sw      $t4,AT_LINE_CURRENT($a1)
    sync
5:  mfc0    $v1,$9
    subu    $v0,$v1,$t8
    sltu    $v0,$v0,$t6
    bnez    $v0,5b
     nop
    b       measure
     nop

    .balign 32
measure:
    index_issue_loop $t0,$t1,$t2,$t3
#ifdef ACCU64_INDEX_RSP
    /* Keep the original sweep and immediate SYNC. The later KSEG1 guard
       is held until DMA retirement so the CPU can't publish via that read. */
    sync
    mfc0    $t6,$9
    lui     $t8,0xa404
    mfc0    $t4,$9
    lw      $t5,16($t8)
    mfc0    $t9,$9
    sw      $t6,AT_RSP_SYNC($a1)
    sw      $t4,AT_RSP_POST_LO($a1)
    sw      $t5,AT_RSP_POST_STATUS($a1)
    sw      $t9,AT_RSP_POST_HI($a1)
.Lwait_rsp:
    lw      $t5,16($t8)
    andi    $v0,$t5,3
    xori    $v0,$v0,3
    beqz    $v0,.Lrsp_done
     mfc0   $v1,$9
    subu    $v0,$v1,$t9
    sltiu   $v0,$v0,20000
    bnez    $v0,.Lwait_rsp
     nop
    jr      $ra
     li     $v0,1
.Lrsp_done:
    sw      $v1,AT_RSP_HALTED($a1)
#endif
#ifdef ACCU64_INDEX_ROWS
    mflo    $t9
settle_age:
    mfc0    $v1,$9
    subu    $v0,$v1,$t3
    sltu    $v0,$v0,$t9
    bnez    $v0,settle_age
     nop
#endif
    jr      $t7
     nop

    .balign 32
order_read:
    mfc0    $t4,$9
    lw      $t8,0($a3)
    or      $t8,$t8,$zero
    mfc0    $t5,$9
    b       after_order
     nop
order_sync:
    mfc0    $t4,$9
    sync
    or      $t8,$zero,$zero
    mfc0    $t5,$9
    b       after_order
     nop
after_order:
    sync
    mfc0    $t6,$9
    sw      $t2,AT_ISSUE_START($a1)
    sw      $t3,AT_ISSUE_END($a1)
    sw      $t4,AT_ORDER_START($a1)
    sw      $t5,AT_ORDER_END($a1)
    sw      $t6,AT_FINAL_SYNC($a1)
    sw      $t8,READ_VALUE($a1)

    /* Verify the backing word and make stale valid cache tags observable
       before any other code can touch these indexes. */
    move    $t0,$a0
    addiu   $t1,$a0,INDICES * 4
    move    $t2,$zero
    move    $t8,$zero
    move    $t9,$zero
7:  lw      $t3,0($t0)
    andi    $t4,$t3,1
    subu    $t3,$t3,$t4
    li      $t6,BACKING_TAG
    beqz    $t4,8f
     nop
    li      $t6,DIRTY_TAG
8:  xor     $t6,$t6,$t2
    lui     $t4,0x2000
    or      $t4,$t3,$t4
    lw      $t5,0($t4)
    xor     $t5,$t5,$t6
    sltu    $t5,$zero,$t5
    addu    $t8,$t8,$t5
    li      $t6,REFILL_TAG
    xor     $t6,$t6,$t2
    sw      $t6,0($t4)
    sync
    lw      $t5,0($t3)
    xor     $t5,$t5,$t6
    sltu    $t5,$zero,$t5
    addu    $t9,$t9,$t5
    addiu   $t0,$t0,4
    bne     $t0,$t1,7b
     addiu  $t2,$t2,1
    sw      $t8,WRITEBACK_ERRORS($a1)
    sw      $t9,INVALID_ERRORS($a1)
    jr      $ra
     move   $v0,$zero
    .end index_order_work
