#include "../tests/dcache_hit_vi/layout.h"

    .set noreorder
    .section .text.dcache_hit_vi,"ax",@progbits

    .macro sample_pair left,right,offset
        lw      $t0,0(\left)
        lw      $t1,12(\left)
        lw      $t2,0(\right)
        lw      $t3,12(\right)
        sw      $t0,\offset($s0)
        sw      $t1,\offset+4($s0)
        sw      $t2,\offset+8($s0)
        sw      $t3,\offset+12($s0)
    .endm

    .macro cache_pair
        cache   0x15,0($s1)
        cache   0x15,0($s2)
    .endm

    .balign 32
    .globl hit_measure
    .ent hit_measure
hit_measure:
    /* Save the C frame before making either work line resident. */
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $ra,28($sp)

    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    li      $s3,LEFT_STORE
    li      $s4,RIGHT_STORE
    lui     $t0,0x2000
    addu    $s5,$s1,$t0
    addu    $s6,$s2,$t0

    lui     $t8,%hi(hit_code)
    addiu   $t8,$t8,%lo(hit_code)
    cache   0x14,0($t8)
    cache   0x14,32($t8)
    lw      $t0,0($s1)
    lw      $t0,0($s2)
    andi    $t0,$a3,1
    li      $t1,LEFT_DIRTY
    beqz    $t0,right_seed
     nop
    sw      $t1,0($s1)
right_seed:
    andi    $t0,$a3,2
    li      $t1,RIGHT_DIRTY
    beqz    $t0,physical_seed
     nop
    sw      $t1,0($s2)
physical_seed:
    li      $t0,LEFT_EXTERNAL
    li      $t1,RIGHT_EXTERNAL
    sw      $t0,12($s5)
    sw      $t1,12($s6)
    sync
    sample_pair $s1,$s2,CACHED
    sample_pair $s5,$s6,BACKING

    /* The last uncached access precedes the Count wait and selector. */
    lw      $t5,DEADLINE($s0)
    lw      $t6,TARGET_PHASE($s0)
    li      $t7,0xaaaaaaab
    li      $a3,96
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t5
    bltz    $t0,1b
     nop

/* Tag (Count mod 3, immediate-read half) without touching the RCP bus.
   The occasional longer back edge changes both phase cadences. */
    .balign 32
selector:
    mfc0    $v0,$9
    or      $t0,$v0,$zero
    subu    $t1,$v0,$t0
    multu   $v0,$t7
    mfhi    $v1
    srl     $v1,$v1,1
    sll     $t0,$v1,1
    addu    $v1,$v1,$t0
    subu    $v1,$v0,$v1
    sll     $t1,$t1,8
    or      $v1,$v1,$t1
    beq     $v1,$t6,selected
     addiu  $a3,$a3,-1
    beqz    $a3,selected
     andi   $t0,$a3,7
    bnez    $t0,selector
     nop
    nop
    nop
    nop
    b       selector
     nop

selected:
    jalr    $t8
     nop
#if DCACHE_HIT_SHORT_BODY != HIT_SHORT_CACHE_SYNC
    /* Finish the isolation arms' publication protocol outside the bracket. */
    cache_pair
    sync
#endif

    /* This VI read is outside the timed instruction sequence. */
    lui     $a1,0xa440
    mfc0    $a2,$9
    lw      $a1,16($a1)
    mfc0    $t4,$9
    sw      $t0,OPEN_COUNT($s0)
    sw      $t1,OPEN_FORWARDED($s0)
    sw      $t2,OPEN_HALF($s0)
    sw      $t3,CLOSE_COUNT($s0)
    sw      $a1,POST_BEAM($s0)
    sw      $a2,POST_BEAM_LO($s0)
    sw      $t4,POST_BEAM_HI($s0)
    sw      $v0,SELECT_COUNT($s0)
    sw      $v1,SELECT_TAG($s0)
    addiu   $a3,$a3,-96
    subu    $a3,$zero,$a3
    sw      $a3,ATTEMPTS($s0)

    sample_pair $s5,$s6,PUBLISHED
    li      $t0,LEFT_REFILL
    li      $t1,RIGHT_REFILL
    sw      $t0,0($s5)
    sw      $t0,12($s5)
    sw      $t1,0($s6)
    sw      $t1,12($s6)
    sync
    sample_pair $s1,$s2,REFILL

    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $ra,28($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .end hit_measure

    /* Both templates execute at hit_code, with the same closing
       Count aperture for every variant of the short body. */
    .macro count_open
        mfc0    $t0,$9
        or      $t1,$t0,$zero
        subu    $t2,$t0,$t1
        nop
    .endm

    .macro prefix
        count_open
        cache_pair
        sync
    .endm

    .macro sample_end
        mfc0    $t3,$9
        nop
        jr      $ra
         nop
    .endm

    .balign 32
    .globl hit_short,hit_short_end
hit_short:
#if DCACHE_HIT_SHORT_BODY == HIT_SHORT_CACHE_SYNC
    prefix
#else
    count_open
#if DCACHE_HIT_SHORT_BODY == HIT_SHORT_CACHE_PAIR
    cache_pair
#else
    nop
    nop
#endif
    nop
#endif
    sample_end
hit_short_end:

    .balign 32
    .globl hit_full,hit_full_end
hit_full:
    prefix
    sw      $s3,0($s5)
    sw      $s4,0($s6)
    sync
    sample_end
hit_full_end:
