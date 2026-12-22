#include "../../tests/dcache_index_vi/layout.h"

    .set noreorder
    .section .text.index_vi,"ax",@progbits

    /* The beam sampler uses only uncached MMIO and trace stores. */
    .macro beam_edge field
        lui     $t4,0xa440
        mfc0    $t5,$9
        move    $t6,$t5
        lw      $t7,16($t4)
        li      $t9,2000000
.Lsample\@:    mfc0    $t8,$9
        lw      $v1,16($t4)
        andi    $v0,$v1,0x3fe
        xori    $v0,$v0,LAUNCH_LINE
        bnez    $v0,.Lnext\@
         andi   $v0,$t7,0x3fe
        xori    $v0,$v0,LAUNCH_LINE-2
        beqz    $v0,.Lfound\@
         subu   $v0,$t8,$t5
.Lnext\@:    move    $t7,$v1
        sltu    $v0,$v0,$t9
        bnez    $v0,.Lsample\@
         move   $t6,$t8
        jr      $ra
         li     $v0,1
.Lfound\@:    mfc0    $t8,$9
        sw      $t6,\field($a3)
        sw      $t7,\field+8($a3)
        sw      $v1,\field+12($a3)
        sw      $t8,\field+4($a3)
    .endm

    .macro warm label
        lui     $t4,%hi(\label)
        addiu   $t4,$t4,%lo(\label)
        cache   0x14,0($t4)
        cache   0x14,32($t4)
        cache   0x14,64($t4)
    .endm

    .balign 32
    .globl index_vi_work
    .ent index_vi_work
index_vi_work:
    /* a0 and a1 alias the 64 KiB work area. a2 holds the dirty count,
       or -1 for the invalid arm. a3 is an uncached result record.
       The routine makes no cached data accesses outside the work area. */
    addiu   $t0,$a0,CACHE_BYTES
    move    $t1,$a0
1:  cache   0x01,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,1b
     nop
    sync
    lui     $t0,1
    addu    $t0,$t0,$a0
    move    $t1,$a0
    warm    measure_stores
    beam_edge STORE_EDGE
    b       measure_stores
     nop

    .balign 32
measure_stores:
    mfc0    $t2,$9
    nop
    nop
2:  sw      $zero,0($t1)
    sw      $zero,4($t1)
    sw      $zero,8($t1)
    sw      $zero,12($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,2b
     nop
    mfc0    $t3,$9
    sync
    mfc0    $t4,$9
    sw      $t2,STORE_COUNT($a3)
    sw      $t3,STORE_COUNT+4($a3)
    sw      $t4,STORE_COUNT+8($a3)

    /* Check that the final cache-sized window is dirty and its first
       word per line still has the old physical value. */
    addiu   $t1,$t0,-CACHE_BYTES
    subu    $v0,$a1,$a0
    addu    $t2,$t1,$v0
    li      $t3,OLD_WORD
    move    $t6,$zero
    move    $t7,$zero
3:  lw      $t4,0($t1)
    lw      $t5,0($t2)
    xor     $t5,$t5,$t3
    sltu    $t4,$zero,$t4
    sltu    $t5,$zero,$t5
    addu    $t6,$t6,$t4
    addu    $t7,$t7,$t5
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,3b
     addiu  $t2,$t2,LINE_BYTES
    sw      $t6,CACHED_BEFORE($a3)
    sw      $t7,BACKING_BEFORE($a3)

    addiu   $t1,$t0,-CACHE_BYTES
    bltz    $a2,5f
     sll    $t2,$a2,4
    addu    $t1,$t1,$t2
    beq     $t1,$t0,6f
     nop
    /* Hit Writeback publishes the zeroes and leaves valid clean lines. */
4:  cache   0x19,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,4b
     nop
    b       6f
     nop
5:  cache   0x01,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,5b
     nop
6:  sync
    subu    $v0,$a1,$a0
    addu    $t2,$t0,$v0
    addiu   $t1,$t2,-CACHE_BYTES
    /* Set the backing marker again. Only dirty lines should replace it
       in the timed sweep. Do not refill the invalid arm. */
7:  sw      $t3,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t2,7b
     nop
    sync
    addiu   $t1,$t0,-CACHE_BYTES
    warm    measure_sweep
    beam_edge SWEEP_EDGE
    b       measure_sweep
     nop

    .balign 32
measure_sweep:
    mfc0    $t2,$9
    nop
    nop
8:  cache   0x01,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,8b
     nop
    mfc0    $t3,$9
    sync
    mfc0    $t4,$9
    sw      $t2,SWEEP_COUNT($a3)
    sw      $t3,SWEEP_COUNT+4($a3)
    sw      $t4,SWEEP_COUNT+8($a3)

    /* Verify which lines actually wrote back, then change the physical
       words to make any line surviving invalidation observable. */
    move    $t2,$a2
    bgez    $a2,9f
     nop
    move    $t2,$zero
9:  subu    $v0,$a1,$a0
    addiu   $t1,$t0,-CACHE_BYTES
    addu    $t0,$t0,$v0
    addu    $t1,$t1,$v0
    li      $t3,OLD_WORD
    li      $t4,REFILL_WORD
    move    $t7,$zero
    move    $t8,$zero
10: sltu    $t6,$t8,$t2
    addiu   $t6,$t6,-1
    and     $t6,$t6,$t3
    lw      $t5,0($t1)
    xor     $t5,$t5,$t6
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    sw      $t4,0($t1)
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,10b
     addiu  $t8,$t8,1
    sw      $t7,WRITEBACK_ERRORS($a3)
    sync

    subu    $t0,$t0,$v0
    addiu   $t1,$t0,-CACHE_BYTES
    move    $t7,$zero
11: lw      $t5,0($t1)
    xor     $t5,$t5,$t4
    sltu    $t5,$zero,$t5
    addu    $t7,$t7,$t5
    addiu   $t1,$t1,LINE_BYTES
    bne     $t1,$t0,11b
     nop
    sw      $t7,STALE_ERRORS($a3)
    jr      $ra
     move   $v0,$zero
    .end index_vi_work
