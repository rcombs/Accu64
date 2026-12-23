#include "dcache_index.h"
#include "dcache_index_loop.inc"

    .set noreorder
    .section .text.accu_dcache_index,"ax",@progbits
    .macro read_device reg, offset, field
        lw      $t1,\offset(\reg)
        sw      $t1,\field($a3)
    .endm

    .macro devices base
        lui     $t0,0xa404
        read_device $t0,16,\base
        lui     $t0,0xa410
        read_device $t0,12,\base+4
        read_device $t0,0,\base+8
        read_device $t0,4,\base+12
        read_device $t0,8,\base+16
        read_device $t0,16,\base+20
        read_device $t0,20,\base+24
        read_device $t0,24,\base+28
        lui     $t0,0xa450
        read_device $t0,12,\base+32
        read_device $t0,4,\base+36
        lui     $t0,0xa430
        read_device $t0,8,\base+40
        lui     $t0,0xa460
        read_device $t0,16,\base+44
        lui     $t0,0xa480
        read_device $t0,24,\base+48
        lui     $t0,0xa440
        read_device $t0,0,\base+52
    .endm

    .balign 32
    .globl accu_index_sweep
    .ent accu_index_sweep
accu_index_sweep:
    /* a0 is a cache-sized aligned array, a1 its uncached alias, a2 the
       dirty prefix length and a3 the uncached result. No stack spills or
       unrelated KSEG0 data accesses from the initial sweep to refill. */
    addiu   $t0,$a0,8192
    move    $t1,$a0
1:  cache   0x01,0($t1)
    addiu   $t1,$t1,16
    bne     $t1,$t0,1b
     nop
    sync

    move    $t1,$a0
2:  lw      $t2,0($t1)
    addiu   $t1,$t1,16
    bne     $t1,$t0,2b
     nop

    move    $t0,$zero
    move    $t1,$a0
    beqz    $a2,4f
     lui    $t9,0x9900
3:  or      $t2,$t9,$t0
    sw      $t2,0($t1)
    addiu   $t0,$t0,1
    bne     $t0,$a2,3b
     addiu  $t1,$t1,16

4:  move    $t0,$a0
    move    $t1,$a1
    move    $t2,$zero
    lui     $t6,0x1100
    move    $t7,$zero
    move    $t8,$zero
5:  sll     $t4,$t2,2
    or      $t4,$t4,$t6
    lw      $t5,0($t1)
    xor     $t5,$t5,$t4
    sltu    $t5,$zero,$t5
    addu    $t8,$t8,$t5
    /* Select the expected first word with the same instructions for
       every line, irrespective of whether the line was dirtied. */
    sltu    $t5,$t2,$a2
    subu    $t5,$zero,$t5
    or      $t3,$t2,$t9
    xor     $t3,$t3,$t4
    and     $t3,$t3,$t5
    xor     $t3,$t3,$t4
    lw      $t5,0($t0)
    xor     $t5,$t5,$t3
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    addiu   $t0,$t0,16
    addiu   $t2,$t2,1
    sltiu   $t5,$t2,DCACHE_INDICES
    bnez    $t5,5b
     addiu  $t1,$t1,16
    sw      $t7,4($a3)
    sw      $t8,8($a3)

    lui     $t0,%hi(measure_index)
    addiu   $t0,$t0,%lo(measure_index)
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    devices DCACHE_INDEX_BEFORE
    sync

    /* Match the last RDRAM traffic in the 128-dirty-line arm. This
       uncached read sequence follows the snapshot stores and primes the
       page adjacent to the first writeback, without filling D-cache. */
    li      $t4,DCACHE_INDEX_PRIMED_DIRTY
    bne     $a2,$t4,.Lindex_launch
     addiu  $t7,$a1,DCACHE_INDEX_RDRAM_PAGE_BYTES
    li      $t4,8
.Lindex_prime:
    lw      $t2,0($t7)
    addiu   $t4,$t4,-1
    bnez    $t4,.Lindex_prime
     addiu  $t7,$t7,16
    sync
.Lindex_launch:
    move    $t0,$a0
    li      $t1,DCACHE_INDICES
    b       measure_index
     nop

    .balign 32
measure_index:
    /* Adjacent reads use the original NOP slots. The first read at
       each endpoint still brackets the same CACHE loop. */
    mfc0    $t2,$9
    mfc0    $t4,$9
    nop
    dcache_index_loop $t0,$t1
    mfc0    $t3,$9
    mfc0    $t5,$9
    nop
    subu    $t4,$t4,$t2
    subu    $t5,$t5,$t3
    subu    $t3,$t3,$t2
    sw      $t3,0($a3)
    /* Store the opening half in bit zero and the closing half in
       bit one. A difference greater than one Count invalidates them. */
    or      $t2,$t4,$t5
    sltiu   $t2,$t2,2
    sll     $t5,$t5,1
    or      $t4,$t4,$t5
    bnez    $t2,.Lindex_store_halves
     nop
    ori     $t4,$zero,4
.Lindex_store_halves:
    sw      $t4,DCACHE_INDEX_HALVES($a3)
    sync
    devices DCACHE_INDEX_AFTER

    move    $t0,$a1
    move    $t1,$zero
    move    $t7,$zero
7:  or      $t2,$t1,$t6
    andi    $t3,$t1,3
    sltiu   $t3,$t3,1
    srl     $t4,$t1,2
    sltu    $t5,$t4,$a2
    and     $t5,$t5,$t3
    subu    $t5,$zero,$t5
    or      $t4,$t4,$t9
    xor     $t4,$t4,$t2
    and     $t4,$t4,$t5
    xor     $t2,$t2,$t4
    lw      $t3,0($t0)
    xor     $t3,$t3,$t2
    sltu    $t3,$zero,$t3
    addu    $t7,$t7,$t3
    addiu   $t1,$t1,1
    sltiu   $t3,$t1,4*DCACHE_INDICES
    bnez    $t3,7b
     addiu  $t0,$t0,4
    sw      $t7,12($a3)

    /* Change only physical RAM, then use the original KSEG0 aliases
       to detect any lines that survived the Index operation. */
    move    $t0,$a1
    move    $t1,$zero
    lui     $t6,0x6600
8:  or      $t2,$t6,$t1
    sw      $t2,0($t0)
    addiu   $t1,$t1,1
    sltiu   $t3,$t1,DCACHE_INDICES
    bnez    $t3,8b
     addiu  $t0,$t0,16
    sync
    move    $t0,$a0
    move    $t1,$zero
    move    $t7,$zero
9:  or      $t2,$t6,$t1
    lw      $t3,0($t0)
    xor     $t3,$t3,$t2
    sltu    $t3,$zero,$t3
    addu    $t7,$t7,$t3
    addiu   $t1,$t1,1
    sltiu   $t3,$t1,DCACHE_INDICES
    bnez    $t3,9b
     addiu  $t0,$t0,16
    jr      $ra
     sw     $t7,16($a3)
    .end accu_index_sweep
