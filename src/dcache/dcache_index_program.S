#include "dcache_index.h"
#include "dcache_index_loop.inc"
#include "cpu/count_phase_gate.inc"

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
    .globl accu_index_wave_limit, accu_index_wave_last, accu_index_wave_close, accu_index_wave_save_terminal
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
    move    $v0,$a3
    lw      $v1,DCACHE_INDEX_PERIOD($a3)
    lw      $t5,DCACHE_INDEX_PREFIX($a3)
    devices DCACHE_INDEX_BEFORE
    sync

    bnez    $v1,.Lindex_guard_warm
     nop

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
    move    $t1,$t5
    b       measure_index
     nop

.Lindex_guard_warm:
    lw      $t7,DCACHE_INDEX_WAVE_FIRST($a3)
    beqz    $t7,.Lindex_guard_load
     nop
    .irp reg,0,1,2,3,4,5,6,7
    sd      $s\reg,DCACHE_INDEX_WAVE_SAVE+8*\reg($a3)
    .endr
    ori     $t5,$t7,DCACHE_INDEX_WAVE_BIT
.Lindex_guard_load:
    lw      $t2,DCACHE_INDEX_GUARD_HI($a3)
    lw      $t8,DCACHE_INDEX_ORIGIN($a3)
    lw      $a3,DCACHE_INDEX_PHASE_TARGET($a3)
    la      $t0,.Lindex_guard
    la      $t1,.Lindex_guard_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    b       .Lindex_guard
     nop

    .balign 32
.Lindex_guard:
    /* The nominal line period is a projection from the BANK bracket.
       Launch well inside the line, leaving room for bracket and drift. */
    mfc0    $t0,$9
    subu    $t1,$t0,$t2
    divu    $zero,$t1,$v1
    mfhi    $t4
    subu    $t1,$t1,$t4
    addu    $t2,$t2,$t1
    addiu   $t2,$t2,256
    sltiu   $t3,$t4,224
    bnez    $t3,1f
     nop
    addu    $t2,$t2,$v1
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,1b
     nop

    /* The dependent KSEG1 primer is the final memory transfer. */
    lw      $t7,DCACHE_INDEX_RDRAM_PAGE_BYTES($a1)
    or      $t7,$t7,$zero
    move    $t0,$a0
    andi    $t1,$t5,1023
    andi    $t7,$t5,DCACHE_INDEX_WAVE_BIT
    la      $v1,measure_index
    beqz    $t7,.Lindex_choose_phase
     nop
    la      $v1,measure_wave
    sll     $t1,$t1,4
    addu    $t1,$t1,$a0
accu_index_wave_limit:
    addiu   $t5,$a0,8192
.Lindex_choose_phase:
    la      $t9,.Lindex_phase_branch
    accu_count_phase_jump $t8
    .rept 5
    nop
    .endr
.Lindex_phase_branch:
    jr      $v1
     nop

    /* Keep the calibrated cache/advance/branch cadence. The branch
       delay slots take Count witnesses into separate registers. The
       prefix and suffix still issue every CACHE in the same train. */
    .balign 32
measure_wave:
    mfc0    $t2,$9
    mfc0    $t4,$9
    nop
.Lwave_prefix:
    cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwave_prefix
     mfc0   $t3,$9
    .irp reg,s0,s1,s2,s3,s4,s5,s6,s7,t6,t7,t8,v1
    cache   0x01,0($t0)
    addiu   $t0,$t0,16
    b       9f
     mfc0   $\reg,$9
    .balign 32
9:
    .endr
.Lwave_suffix:
    cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t5,.Lwave_suffix
accu_index_wave_last:
     mfc0   $t9,$9
accu_index_wave_close:
    mfc0    $t9,$9
    mfc0    $t5,$9
    move    $a3,$v0
    sw      $t3,DCACHE_INDEX_WAVE_STAMPS($a3)
    .set .Lwave_slot,4
    .irp reg,s0,s1,s2,s3,s4,s5,s6,s7,t6,t7,t8,v1
    sw      $\reg,DCACHE_INDEX_WAVE_STAMPS+.Lwave_slot($a3)
    .set .Lwave_slot,.Lwave_slot+4
    .endr
    .irp reg,0,1,2,3,4,5,6,7
    ld      $s\reg,DCACHE_INDEX_WAVE_SAVE+8*\reg($a3)
    .endr
    move    $t3,$t9
    b       .Lindex_guard_end
accu_index_wave_save_terminal:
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
    move    $a3,$v0
    .balign 32
.Lindex_guard_end:
    sw      $t2,DCACHE_INDEX_OPENING($a3)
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

    /* A prefix visit still exercises and verifies every index. */
    addiu   $t1,$a0,8192
    subu    $t1,$t1,$t0
    srl     $t1,$t1,4
    beqz    $t1,.Lindex_finish
     nop
    dcache_index_loop $t0,$t1
.Lindex_finish:
    sync
    devices DCACHE_INDEX_AFTER

    lui     $t6,0x1100
    lui     $t9,0x9900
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

    .section .rodata.index_close_instructions,"a",@progbits
    .balign 4
    .globl accu_index_close_instructions
accu_index_close_instructions:
    addiu   $t5,$a0,8192
    addiu   $t5,$a0,16*DCACHE_INDEX_CLOSE_SHORT
    mfc0    $t9,$9
    mfc0    $t1,$9
    nop
    sw      $t1,DCACHE_INDEX_WAVE_TERMINAL($a3)
