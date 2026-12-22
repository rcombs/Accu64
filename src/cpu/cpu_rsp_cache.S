#include "rsp/rsp_cache.h"

    .section .text.accu_rsp_cache,"ax",@progbits
    .set noreorder
    .macro  sample_tag offset
    mfc0    $t6,$28
    mfc0    $t7,$29
    nop
    nop
    cache   0x05,0($a0)             /* Index Load Tag D. */
    nop
    nop
    nop
    mfc0    $t5,$28
    nop
    sw      $t5,\offset($a3)
    mtc0    $t6,$28
    mtc0    $t7,$29
    nop
    nop
    nop
    .endm

    .balign 32
    .globl accu_rsp_cache_probe
    .ent accu_rsp_cache_probe
accu_rsp_cache_probe:
    /* a0 and a1 address the same line through KSEG0 and KSEG1. a2 is
     * the control arm, a3 is uncached readback. Keep the stack and all
     * unrelated cached loads out of the prime-to-publication sequence.
     */
    move    $t9,$ra
    lw      $t0,0($a0)
    lw      $t1,16($a0)
    sw      $t0,0($a3)
    sw      $t1,4($a3)

    li      $t1,RSP_CACHE_TAG_ARM
    bne     $a2,$t1,1f
     nop
    sample_tag RSP_CACHE_TAG_FRESH_OFFSET
1:
    move    $t0,$a0
    li      $t1,1
    bne     $a2,$t1,1f
     li     $t2,0x6a1d
    move    $t0,$a1
1:  sh      $t2,2($t0)
    sync
    jal     .Lcache_dma
     addiu  $t8,$a3,12              /* Before writeback. */
    beqz    $v0,.Lcache_return
     move   $t0,$a0

    li      $t1,RSP_CACHE_TAG_ARM
    bne     $a2,$t1,1f
     nop
    sample_tag RSP_CACHE_TAG_BEFORE_OFFSET
1:
    li      $t1,2
    bne     $a2,$t1,2f
     nop
    addiu   $t0,$t0,16              /* Hit another primed line. */
2:  li      $t1,RSP_CACHE_DIRTY_CONFLICT_ARM
    beq     $a2,$t1,.Lafter_writeback
     nop
    cache   0x19,0($t0)             /* Hit Writeback D. */
.Lafter_writeback:
    sync
    jal     .Lcache_dma
     addiu  $t8,$a3,56              /* After writeback. */
    beqz    $v0,.Lcache_return
     nop

    li      $t1,RSP_CACHE_TAG_ARM
    bne     $a2,$t1,1f
     nop
    sample_tag RSP_CACHE_TAG_AFTER_OFFSET
1:
    sltiu   $t1,$a2,RSP_CACHE_CONFLICT_ARM
    bnez    $t1,1f
     nop
    li      $t0,RSP_CACHE_EXTERNAL_WORD
    sw      $t0,0($a1)              /* Change backing while the line remains resident. */
    sync
    lw      $t1,0($a1)
    lw      $t2,0($a0)
    lw      $t3,RSP_CACHE_CONFLICT_DISTANCE($a0)
    sync
    lw      $t4,0($a1)
    sw      $t1,RSP_CACHE_CONFLICT_OFFSET($a3)
    sw      $t2,RSP_CACHE_CONFLICT_OFFSET+4($a3)
    sw      $t3,RSP_CACHE_CONFLICT_OFFSET+8($a3)
    sw      $t4,RSP_CACHE_CONFLICT_OFFSET+12($a3)
1:
    cache   0x11,0($a0)             /* Hit Invalidate D, no writeback. */
    sync
    lw      $t0,0($a0)
    sw      $t0,8($a3)
.Lcache_return:
    jr      $t9
     nop
    .end accu_rsp_cache_probe

/* The RSP program is installed at 0x520 and issues the same DMA each time.
 * Bracket the cached read with backing RAM reads, then sample the DMA.
 */
.Lcache_dma:
    lw      $t3,0($a1)
    lw      $t4,0($a0)
    lw      $t5,0($a1)
    sw      $t3,0($t8)
    sw      $t4,4($t8)
    sw      $t5,8($t8)
    lui     $t0,0xa404              /* SP registers. */
    lui     $t1,0xa408              /* SP PC. */
    lui     $t2,0xa400
    sw      $zero,0x6c0($t2)        /* Require a fresh transfer in each phase. */
    sw      $zero,0x6c4($t2)
    sw      $zero,0x6c8($t2)
    sw      $zero,0x6cc($t2)
    li      $t3,0x520
    sw      $t3,0($t1)
    sync
    li      $t3,0xad                /* Release, clear BROKE/IRQ/STEP/INTR_BREAK. */
    sw      $t3,16($t0)
    sync
    lui     $t4,1                  /* Bounded 65,536 polls. */
3:  lw      $t3,16($t0)
    andi    $t3,$t3,0xf
    li      $t5,3                   /* Halted at BREAK, BUSY and FULL clear. */
    beq     $t3,$t5,4f
     addiu  $t4,$t4,-1
    bnez    $t4,3b
     nop
    jr      $ra
     move   $v0,$zero

4:  lw      $t3,0x6c0($t2)
    lw      $t4,0x6c4($t2)
    lw      $t5,0x6c8($t2)
    lw      $t6,0x6cc($t2)
    sw      $t3,12($t8)
    sw      $t4,16($t8)
    sw      $t5,20($t8)
    sw      $t6,24($t8)
    lw      $t3,0($t0)
    lw      $t4,4($t0)
    lw      $t5,8($t0)
    lw      $t6,0($t1)
    sw      $t3,28($t8)
    sw      $t4,32($t8)
    sw      $t5,36($t8)
    sw      $t6,40($t8)
    jr      $ra
     li     $v0,1
