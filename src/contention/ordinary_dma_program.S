#include "rsp/rsp_prefix.h"

/* This position-independent program is copied to IMEM. The CPU patches only
 * the two length writes and the COP0 registers in their admission waits. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_prefix_begin
    .globl accu_rsp_prefix_wait_first
    .globl accu_rsp_prefix_first
    .globl accu_rsp_prefix_wait_second
    .globl accu_rsp_prefix_second
    .globl accu_rsp_prefix_end
accu_rsp_prefix_begin:
    ori     $1,$0,RSP_PREFIX_TABLE
    ori     $7,$0,RSP_PREFIX_TABLE + 8 * RSP_PREFIX_COUNT
    lw      $4,RSP_PREFIX_LENGTH($0)
    or      $6,$0,$0
1:
    lw      $2,0($1)
    lw      $3,4($1)
2:
accu_rsp_prefix_wait_first:
    mfc0    $5,$6
    bne     $5,$0,2b
     addu   $6,$6,$5              /* Count asserted BUSY or FULL samples. */
    mtc0    $2,$0
    mtc0    $3,$1
accu_rsp_prefix_first:
    mtc0    $4,$2
    lw      $2,8($1)
    lw      $3,12($1)
3:
accu_rsp_prefix_wait_second:
    mfc0    $5,$6
    bne     $5,$0,3b
     addu   $6,$6,$5
    mtc0    $2,$0
    mtc0    $3,$1
accu_rsp_prefix_second:
    mtc0    $4,$2
    addiu   $1,$1,16
    mfc0    $5,$5                  /* Sample queue occupancy after the offer. */
    sll     $5,$5,24
    bne     $1,$7,1b
     addu   $6,$6,$5
    sw      $6,RSP_PREFIX_RESULT + 8($0)
4:  mfc0    $5,$6
    bne     $5,$0,4b
     addu   $6,$6,$5
    sw      $6,RSP_PREFIX_RESULT($0)
    sw      $1,RSP_PREFIX_RESULT + 4($0)
    break   0
accu_rsp_prefix_end:
    .set pop

/* CPU observer. a0 is four words (release upper, IRQ lower, IRQ upper,
 * Cause) and a1 is the timeout in Count. Warm the code before release.
 * The polling window then contains only cached instructions and CP0 reads. */
    .section .text.accu_rsp_prefix_cause,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_rsp_prefix_cause
    .ent accu_rsp_prefix_cause
accu_rsp_prefix_cause:
    la      $t0,.Lrelease
    la      $t1,.Lcaptured
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bne     $t2,$zero,5b
     nop
    lui     $t0,0xa404
    ori     $t1,$zero,RSP_PREFIX_RELEASE
    or      $t7,$zero,$zero
    .balign 32
.Lrelease:
    mfc0    $t2,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t3,$9
    nop
    subu    $t3,$t3,$t2
6:  mfc0    $t4,$9
    mfc0    $t5,$13
    subu    $t4,$t4,$t2
    andi    $t6,$t5,0x400
    bne     $t6,$zero,7f
     sltu   $t9,$t4,$a1
    bne     $t9,$zero,6b
     or     $t7,$t4,$zero
    b       .Lcaptured
     or     $t8,$zero,$zero
7:  mfc0    $t8,$9
    nop
    subu    $t8,$t8,$t2
.Lcaptured:
    sw      $t3,0($a0)
    sw      $t7,4($a0)
    sw      $t8,8($a0)
    jr      $ra
     sw     $t5,12($a0)
    .end accu_rsp_prefix_cause
    .set pop
