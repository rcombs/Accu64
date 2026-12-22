#include "../../tests/dcache_index_order/layout.h"
#include "dcache_index_issue.inc"
#ifdef ACCU64_INDEX_RSP
#include "dcache_index_rsp_layout.h"
#endif

    .set noreorder
#ifdef ACCU64_INDEX_ORDER_PHASE
    .section .text.accu64.after_timing.index_order_phase,"ax",@progbits
#else
    .text
#endif
    .balign 32
    .globl index_order_work
    .ent index_order_work
index_order_work:
    /* a0 holds the uncached plan (KSEG0 line address plus dirty bit);
       a1 is the uncached trace. a2 holds uncached launch parameters.
       Keep stack and ordinary cached data out of this interval. */
#ifdef ACCU64_INDEX_ORDER_PHASE
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    move    $s5,$a3
#endif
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
4:
#ifdef ACCU64_INDEX_ORDER_PHASE
    la      $t2,.Lwarm_begin
    la      $v0,.Lwarm_end
.Lwarm:
    cache   0x14,0($t2)
    addiu   $t2,$t2,32
    bne     $t2,$v0,.Lwarm
     nop
    b       .Lwarm_begin
     nop
    .balign 32
.Lwarm_begin:
#else
    la      $t2,measure
    cache   0x14,0($t2)
    cache   0x14,32($t2)
    cache   0x14,64($t2)
    cache   0x14,96($t2)
#endif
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
#ifdef ACCU64_INDEX_ORDER_PHASE
    b       .Lphase_return
#else
    jr      $ra
#endif
     li     $v0,1
edge_ready:
    mfc0    $t8,$9
#ifdef ACCU64_INDEX_ORDER_PHASE
    mfc0    $s0,$9
#endif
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
#ifdef ACCU64_INDEX_ORDER_PHASE
    /* Coarse wait uses the original Count loop, slightly ahead of
       launch. Resolve its overshoot in CPU clocks, then enter the
       warmed NOP sled at the matching slot for the requested opening. */
    mfc0    $v1,$9
    mfc0    $v0,$9
    lui     $s1,%hi(measure)
    addiu   $s1,$s1,%lo(measure)
    subu    $v0,$v0,$v1
    subu    $v1,$v1,$t8
    sll     $v1,$v1,1
    subu    $s6,$s0,$t8
    addu    $v1,$v1,$v0
    subu    $v1,$v1,$s6
    sll     $t6,$t6,1
    addu    $t6,$t6,$s5
    addiu   $t6,$t6,2*INDEX_ORDER_PHASE_RESERVE-20
    subu    $t6,$t6,$v1
    sltiu   $v0,$t6,65
    beqz    $v0,.Lphase_bound
     sll    $t6,$t6,2
    subu    $s1,$s1,$t6
    jr      $s1
     nop

    .balign 32
    .rept 64
    nop
    .endr
#else
    b       measure
     nop
#endif

    .balign 32
measure:
#ifdef ACCU64_INDEX_ORDER_PHASE
    /* First old NOP is the adjacent opening-half witness. The 512
       visits and closing stamp use the original issue instructions. */
    mfc0    $t2,$9
    mfc0    $s1,$9
    nop
.Lphase_sweep:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lphase_sweep
     nop
    mfc0    $t3,$9
    jr      $t7
     mfc0   $s2,$9

    /* The original branch and delay between order-end and SYNC
       are two slots. Use those for a Count witness and a NOP. */
    .macro phase_order name,read
    .balign 32
\name:
    mfc0    $t4,$9
    .if \read
    lw      $t8,0($a3)
    or      $t8,$t8,$zero
    .else
    sync
    or      $t8,$zero,$zero
    .endif
    mfc0    $t5,$9
    mfc0    $s3,$9
    nop
    sync
    mfc0    $t6,$9
    mfc0    $s4,$9
    b       .Lphase_record
     nop
    .endm
    phase_order order_read,1
    phase_order order_sync,0
    .balign 32
.Lwarm_end:
.Lphase_record:
    sw      $s0,AT_PHASE_EDGE_NEXT($a1)
    sw      $s1,AT_PHASE_ISSUE_NEXT($a1)
    sw      $s2,AT_PHASE_ORDER_PREVIOUS($a1)
    sw      $s3,AT_PHASE_ORDER_NEXT($a1)
    sw      $s4,AT_PHASE_SYNC_NEXT($a1)
#else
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
#endif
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
#ifdef ACCU64_INDEX_ORDER_PHASE
    move    $v0,$zero
.Lphase_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    jr      $ra
     addiu  $sp,$sp,64
.Lphase_bound:
    b       .Lphase_return
     li     $v0,1
#else
    jr      $ra
     move   $v0,$zero
#endif
    .end index_order_work
