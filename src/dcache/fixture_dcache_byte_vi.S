#include "../../tests/dcache_byte_vi/layout.h"

    .set noreorder
    .text
    .balign 32
    .globl stream_measure
    .ent stream_measure
stream_measure:
    /* a0 = target, a1 = victim, a2 = (dirty << 2) | kernel,
       a3 = address of uncached result. */
    andi    $t8,$a2,3
    srl     $a2,$a2,2
    la      $t0,.Lhot
    la      $t1,.Lhot_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    move    $t0,$a1
    addiu   $t1,$a1,CACHE_BYTES
2:  cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,2b
     nop
    sync

    /* Both variants install exactly the same tags. CACHE 0x19 publishes
       the clean copy and leaves it resident. No cached data until Start. */
    li      $t3,VICTIM_TAG
    move    $t0,$a1
3:  sw      $t3,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,3b
     nop
    bnez    $a2,5f
     move   $t0,$a1
4:  cache   0x19,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,4b
     nop
5:  sync
    lui     $t3,0x2000
    addu    $t0,$a1,$t3
    addu    $t1,$t1,$t3
    lw      $t4,0($t0)
    lw      $t5,-LINE_BYTES($t1)
    sw      $t4,VICTIM_FIRST($a3)
    sw      $t5,VICTIM_LAST($a3)
    la      $t9,.Lbytes
    beqz    $t8,6f
     nop
    la      $t9,.Ldense
    addiu   $t8,$t8,-1
    beqz    $t8,6f
     nop
    la      $t9,.Lspaced
6:  addiu   $a1,$a0,CACHE_BYTES
    addiu   $a2,$a0,CACHE_BYTES/2
    lui     $t6,0xa440
    mfc0    $t0,$9
    move    $t1,$t0
    lw      $t2,16($t6)
    li      $t7,1900000
    b       .Lhot
     nop

    .balign 32
.Lhot:
    mfc0    $t3,$9
    lw      $t4,16($t6)
    andi    $t5,$t4,0x3fe
    xori    $t5,$t5,BEAM_LINE
    bnez    $t5,.Lnext
     andi   $t5,$t2,0x3fe
    xori    $t5,$t5,BEAM_LINE-2
    beqz    $t5,.Lready
     nop
.Lnext:
    subu    $t5,$t3,$t0
    sltu    $t5,$t5,$t7
    move    $t2,$t4
    bnez    $t5,.Lhot
     move   $t1,$t3
    jr      $ra
     li     $v0,1
.Lready:
    mfc0    $t3,$9
    jr      $t9
     nop

    /* The half boundary is sampled in registers. The inner body and
       its instruction addresses are unchanged in the second half. */
    .macro stream entry,stride,store,gap
    .balign 32
\entry:
    mfc0    $v0,$9
.Lstore\@:
    .rept   \gap
    nop
    .endr
    addiu   $a0,$a0,\stride
    sltu    $t0,$a0,$a2
    bnez    $t0,.Lstore\@
     \store $zero,-\stride($a0)
    bne     $a0,$a1,.Lhalf\@
     nop
    mfc0    $t7,$9
    b       .Lfinish
     nop
.Lhalf\@:
    mfc0    $v1,$9
    b       .Lstore\@
     move   $a2,$a1
    .endm

    stream .Lbytes,1,sb,0
    stream .Ldense,16,sw,0
    stream .Lspaced,16,sw,96

.Lfinish:
    sync
    mfc0    $t8,$9
    lw      $t5,16($t6)
    sw      $t1,EDGE_LO($a3)
    sw      $t3,EDGE_HI($a3)
    sw      $t2,EDGE_PREVIOUS($a3)
    sw      $t4,EDGE_CURRENT($a3)
    sw      $v0,START_COUNT($a3)
    sw      $v1,MID_COUNT($a3)
    sw      $t7,END_COUNT($a3)
    sw      $t8,SYNC_COUNT($a3)
    sw      $t5,END_LINE($a3)
    jr      $ra
     move   $v0,$zero
    .balign 32
.Lhot_end:
    .end stream_measure
