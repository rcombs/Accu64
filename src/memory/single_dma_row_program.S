#include "rsp/rsp_dma_row.h"

/* Same local and RDRAM addresses on every iteration. The CPU patches the
 * single RD_LEN write to NOP for the matched no-DMA control. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_row_begin
    .globl accu_rsp_row_offer
    .globl accu_rsp_row_end
accu_rsp_row_begin:
    lw      $1,RSP_ROW_INPUT($0)
    lw      $2,RSP_ROW_INPUT + 4($0)
    lw      $3,RSP_ROW_INPUT + 8($0)
    lw      $4,RSP_ROW_INPUT + 12($0)
    or      $6,$0,$0
    or      $7,$0,$0
1:  mtc0    $1,$0
    mtc0    $2,$1
accu_rsp_row_offer:
    mtc0    $3,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     addu   $6,$6,$5
    addiu   $4,$4,-1
    bne     $4,$0,1b
     addiu  $7,$7,1
    sw      $6,RSP_ROW_RESULT($0)
    sw      $7,RSP_ROW_RESULT + 4($0)
    break   0
accu_rsp_row_end:
    .set pop

/* a0: BREAK bracket; a1: timeout; a2: first sample Count; a3: snapshot.
 * Warm the cached Cause observer before launch. Bracket the intervening
 * one-shot SP MMIO sequence with DRAM cursor reads. */
#include "rsp/rsp_prefix.h"
    .section .text.accu_rsp_page_snapshot,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .globl accu_rsp_page_snapshot
    .ent accu_rsp_page_snapshot
accu_rsp_page_snapshot:
    addiu   $sp,$sp,-24
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    la      $t0,.Lseam_release
    la      $t1,.Lseam_store
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bne     $t2,$zero,1b
     nop
    lui     $t0,0xa404
    ori     $t1,$zero,RSP_PREFIX_RELEASE
    or      $t7,$zero,$zero
    or      $t8,$zero,$zero
    .balign 32
.Lseam_release:
    mfc0    $t2,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t3,$9
    nop
    subu    $t3,$t3,$t2
2:  mfc0    $t4,$9
    mfc0    $t5,$13
    subu    $t4,$t4,$t2
    bnez    $t8,4f
     andi   $t6,$t5,0x400
    bnez    $t6,3f
     nop
    b       4f
     move   $t7,$t4
3:  mfc0    $t8,$9
    nop
    subu    $t8,$t8,$t2
4:  sltu    $t9,$t4,$a2
    bnez    $t9,2b
     nop
    mfc0    $t1,$9
    lw      $s0,4($t0)
    mfc0    $t6,$9
    lw      $s4,16($t0)
    mfc0    $v1,$9
    lw      $s1,0($t0)
    lw      $s2,8($t0)
    lw      $s3,12($t0)
    lw      $s5,4($t0)
    mfc0    $v0,$9
    bnez    $t8,.Lseam_store
     nop
5:  mfc0    $t4,$9
    mfc0    $t5,$13
    subu    $t4,$t4,$t2
    andi    $t9,$t5,0x400
    bnez    $t9,6f
     sltu   $t9,$t4,$a1
    bnez    $t9,5b
     move   $t7,$t4
    b       .Lseam_store
     nop
6:  mfc0    $t8,$9
    nop
    subu    $t8,$t8,$t2
.Lseam_store:
    sw      $t3,0($a0)
    sw      $t7,4($a0)
    sw      $t8,8($a0)
    sw      $t5,12($a0)
    subu    $t1,$t1,$t2
    subu    $t6,$t6,$t2
    subu    $v0,$v0,$t2
    sw      $t1,0($a3)
    sw      $t6,4($a3)
    sw      $v0,8($a3)
    sw      $s0,12($a3)
    sw      $s1,16($a3)
    sw      $s2,20($a3)
    sw      $s3,24($a3)
    sw      $s4,28($a3)
    sw      $s5,32($a3)
    subu    $v1,$v1,$t2
    sw      $v1,36($a3)
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    jr      $ra
     addiu  $sp,$sp,24
    .end accu_rsp_page_snapshot
    .set pop
