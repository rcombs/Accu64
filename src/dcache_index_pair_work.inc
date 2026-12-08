#include "dcache_index_pair_layout.h"

    .balign 32
    .globl accu_dcache_index_pair_work
    .ent accu_dcache_index_pair_work
accu_dcache_index_pair_work:
    /* Only registers, the uncached plan and trace, MMIO, and the test area
       are used while the requested physical arena contains the fixture. */
    lui     $t8,0x2000
    or      $t0,$a0,$t8
    addiu   $t1,$t0,CACHE_BYTES
    li      $t2,INITIAL_WORD
    li      $t3,PAIR_NEIGHBOR
    li      $t4,PAIR_WORD2
    li      $t5,PAIR_WORD3
    li      $t6,PAIR_GUARD
    sw      $t6,-16($t0)
    sw      $t6,-12($t0)
    sw      $t6,-8($t0)
    sw      $t6,-4($t0)
    sw      $t6,0($t1)
    sw      $t6,4($t1)
    sw      $t6,8($t1)
    sw      $t6,12($t1)
.Lpair_seed:
    sw      $t2,0($t0)
    sw      $t3,4($t0)
    sw      $t4,8($t0)
    sw      $t5,12($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lpair_seed
     nop
    sync

    move    $t0,$a0
    or      $t1,$t0,$t8
    move    $t2,$a1
    addiu   $t9,$a0,CACHE_BYTES
    li      $t6,DIRTY_TAG
    li      $t7,BACKING_TAG
    andi    $v0,$a3,PAIR_NEIGHBOR_MARK
    beqz    $v0,.Lpair_mark_ready
     move   $t8,$t3
    li      $t8,PAIR_SHADOW
.Lpair_mark_ready:
    andi    $v0,$a3,PAIR_FOUR_STORES
.Lpair_prepare:
    lw      $t4,0($t2)
    lw      $t5,0($t0)
    beqz    $t4,.Lpair_mark_backing
     nop
    beqz    $v0,.Lpair_mark_backing
     sw     $t6,0($t0)
    sw      $t3,4($t0)
    li      $t5,PAIR_WORD2
    sw      $t5,8($t0)
    li      $t5,PAIR_WORD3
    sw      $t5,12($t0)
.Lpair_mark_backing:
    sw      $t7,0($t1)
    sw      $t8,4($t1)
    addiu   $t2,$t2,4
    addiu   $t1,$t1,LINE_BYTES
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t9,.Lpair_prepare
     nop
    sync
    addiu   $t0,$t1,-CACHE_BYTES
    lw      $t2,4($t0)
    lw      $t3,244($t0)
    lw      $t4,7684($t0)
    sw      $t2,PAIR_NEIGHBOR_BEFORE($a2)
    sw      $t3,PAIR_NEIGHBOR_BEFORE+4($a2)
    sw      $t4,PAIR_NEIGHBOR_BEFORE+8($a2)

    move    $t0,$a0
    addiu   $t1,$a0,CACHE_BYTES
    la      $t2,.Lpair_measure
    cache   0x14,0($t2)
    cache   0x14,32($t2)
    cache   0x14,64($t2)
    cache   0x14,96($t2)
    sync
    lui     $t8,0xa440
    mfc0    $t2,$9
    move    $t5,$t2
    lw      $t7,16($t8)
    li      $t9,2000000
.Lpair_poll:
    mfc0    $t3,$9
    lw      $v1,16($t8)
    andi    $v0,$v1,0x3fe
    xori    $v0,$v0,192
    bnez    $v0,.Lpair_next
     andi   $v0,$t7,0x3fe
    xori    $v0,$v0,190
    beqz    $v0,.Lpair_edge
     nop
.Lpair_next:
    subu    $v0,$t3,$t2
    sltu    $v0,$v0,$t9
    move    $t7,$v1
    bnez    $v0,.Lpair_poll
     move   $t5,$t3
    jr      $ra
     li     $v0,1
.Lpair_edge:
    mfc0    $t6,$9
    andi    $v0,$a3,PAIR_LATE
    beqz    $v0,.Lpair_measure
     sll    $t9,$v0,6
.Lpair_delay:
    mfc0    $t3,$9
    subu    $v0,$t3,$t6
    sltu    $v0,$v0,$t9
    bnez    $v0,.Lpair_delay
     nop
    b       .Lpair_measure
     nop

    .balign 32
.Lpair_measure:
    index_issue_loop $t0,$t1,$t2,$t3
    sync
    mfc0    $t4,$9
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t9,$9
    sw      $t5,PAIR_EDGE_LO($a2)
    sw      $t6,PAIR_EDGE_HI($a2)
    sw      $t7,PAIR_EDGE_PREV($a2)
    sw      $v1,PAIR_EDGE_NOW($a2)
    sw      $t2,PAIR_ISSUE($a2)
    sw      $t3,PAIR_ISSUED($a2)
    sw      $t4,PAIR_SYNCED($a2)
    sw      $t0,PAIR_POST_LO($a2)
    sw      $t9,PAIR_POST_HI($a2)
    sw      $t1,PAIR_POST_BEAM($a2)

    lui     $t8,0x2000
    or      $t0,$a0,$t8
    lw      $t2,4($t0)
    lw      $t3,244($t0)
    lw      $t4,7684($t0)
    sw      $t2,PAIR_NEIGHBOR_AFTER($a2)
    sw      $t3,PAIR_NEIGHBOR_AFTER+4($a2)
    sw      $t4,PAIR_NEIGHBOR_AFTER+8($a2)

    li      $t1,PAIR_GUARD
    addiu   $t2,$t0,CACHE_BYTES
    move    $t3,$zero
    .irp offset,-16,-12,-8,-4
    lw      $t4,\offset($t0)
    xor     $t4,$t4,$t1
    sltu    $t4,$zero,$t4
    addu    $t3,$t3,$t4
    .endr
    .irp offset,0,4,8,12
    lw      $t4,\offset($t2)
    xor     $t4,$t4,$t1
    sltu    $t4,$zero,$t4
    addu    $t3,$t3,$t4
    .endr
    sw      $t3,PAIR_GUARD_ERRORS($a2)

    move    $t0,$a0
    or      $t1,$a0,$t8
    move    $t2,$a1
    addiu   $t3,$t0,CACHE_BYTES
    move    $t8,$zero
    move    $t9,$zero
    andi    $v0,$a3,PAIR_NEIGHBOR_MARK
    li      $a3,PAIR_NEIGHBOR
    beqz    $v0,.Lpair_verify
     nop
    li      $a3,PAIR_SHADOW
.Lpair_verify:
    lw      $t4,0($t2)
    li      $t5,BACKING_TAG
    beqz    $t4,.Lpair_read
     move   $t6,$a3
    li      $t5,DIRTY_TAG
    li      $t6,PAIR_NEIGHBOR
.Lpair_read:
    lw      $t7,0($t1)
    xor     $t7,$t7,$t5
    sltu    $t7,$zero,$t7
    addu    $t8,$t8,$t7
    lw      $t7,4($t1)
    xor     $t7,$t7,$t6
    sltu    $t7,$zero,$t7
    addu    $t8,$t8,$t7
    li      $t5,PAIR_WORD2
    lw      $t7,8($t1)
    xor     $t7,$t7,$t5
    sltu    $t7,$zero,$t7
    addu    $t8,$t8,$t7
    li      $t5,PAIR_WORD3
    lw      $t7,12($t1)
    xor     $t7,$t7,$t5
    sltu    $t7,$zero,$t7
    addu    $t8,$t8,$t7
    li      $t5,REFILL_TAG
    sw      $t5,0($t1)
    sync
    lw      $t7,0($t0)
    xor     $t7,$t7,$t5
    sltu    $t7,$zero,$t7
    addu    $t9,$t9,$t7
    addiu   $t1,$t1,LINE_BYTES
    addiu   $t2,$t2,4
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t3,.Lpair_verify
     nop
    sw      $t8,PAIR_WRITEBACK_ERRORS($a2)
    sw      $t9,PAIR_INVALID_ERRORS($a2)
    jr      $ra
     move   $v0,$zero
    .end accu_dcache_index_pair_work
