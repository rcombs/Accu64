#include "dcache/dcache_index_rsp_layout.h"
#include "sp_dma_response.h"
#include "sp_dma_break.h"

    .set noreorder
    .set noat

    .section .rodata.accu64.after_scopes.final.1.sp_break_rsp,"a",@progbits
    .balign 16
    .globl sp_dma_break_rsp,sp_dma_break_offer,sp_dma_break_stop,sp_dma_break_end
sp_dma_break_rsp:
    lw      $8,0($zero)
    ori     $9,$zero,7
    ori     $10,$zero,RESPONSE_DESTINATION
    ori     $11,$zero,SP_BREAK_MARK
    mtc0    $10,$0
    mtc0    $8,$1
sp_dma_break_offer:
    mtc0    $9,$2
sp_dma_break_stop:
    break
    break
     nop
sp_dma_break_end:
    .if sp_dma_break_offer-sp_dma_break_rsp != 0x18 || sp_dma_break_stop-sp_dma_break_rsp != 0x1c
    .error "Short DMA and BREAK moved"
    .endif

    .section .text.accu64.after_scopes.final.1.sp_break_cpu,"ax",@progbits
    .balign 32
    .globl accu_sp_dma_break_sample
    .ent accu_sp_dma_break_sample
accu_sp_dma_break_sample:
    /* a0: result; a1: plan. The timed part keeps all output in registers. */
    lw      $t0,8($a1)
    sll     $t0,$t0,2
    la      $v1,.Lread
    subu    $v1,$v1,$t0
    lw      $t3,4($a1)
    lw      $a2,0($a1)
    lw      $a3,12($a1)
    la      $t0,.Ltimed
    la      $t1,.Lend
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    b       .Ltimed
     nop

    /* The fill loop and measured body occupy disjoint I-cache lines. */
    .org accu_sp_dma_break_sample + 0x60, 0
.Ltimed:
    lui     $t6,0xa404
    ori     $t7,$zero,INDEX_RSP_RELEASE
    ori     $t9,$zero,256
    li      $t2,0xaaaaaaab
    la      $t8,.Lrelease
    /* Select a six-slot Count label without writing Count. This steers
       the CPU half and samples relative CPU launch phase. */
.Lbasis:
    mfc0    $t0,$9
    mfc0    $t1,$9
    multu   $t0,$t2
    .rept 12
    nop
    .endr
    mfhi    $t2
    srl     $t2,$t2,1
    sll     $t4,$t2,1
    addu    $t4,$t4,$t2
    subu    $t4,$t0,$t4
    sll     $t4,$t4,1
    subu    $t1,$t1,$t0
    addu    $t4,$t4,$t1
    subu    $t4,$t3,$t4
    sra     $t2,$t4,31
    andi    $t2,$t2,6
    addu    $t4,$t4,$t2
    sll     $t4,$t4,2
    subu    $t8,$t8,$t4
    jr      $t8
     nop
    .rept 5
    nop
    .endr
.Lrelease:
    /* Keep the first Count snapshot beyond the indirect branch target.
       The earlier layout sometimes recorded zero here on direct SC64. */
    nop
    nop
    nop
    mfc0    $v0,$9
    nop
    nop
    nop
    nop
    mfc0    $t0,$9
.Lstore:
    sw      $t7,16($t6)
    .if (.Lstore-.Lbasis)/4 - 5 != 40
    .error "Unexpected launch phase slide"
    .endif
    mfc0    $t1,$9
    move    $t6,$zero
    jr      $v1
     move   $t7,$zero
    .rept SP_BREAK_MAX_SLIDE
    nop
    .endr

.Lread:
    mfc0    $t2,$9
    lw      $t4,0($a2)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    mfc0    $t8,$9
    and     $a1,$t4,$a3
    beq     $a1,$a3,.Lsave
     addiu  $t9,$t9,-1
    move    $t6,$t2
    bnez    $t9,.Lread
     move   $t7,$t5

.Lsave:
    sw      $v0,SP_BREAK_PHASE_EARLY($a0)
    sw      $t0,SP_BREAK_ISSUE_LO($a0)
    sw      $t1,SP_BREAK_ISSUE_HI($a0)
    sw      $t2,SP_BREAK_READ_LO($a0)
    sw      $t5,SP_BREAK_READ_HI($a0)
    sw      $t8,SP_BREAK_READ_NEXT($a0)
    sw      $t4,SP_BREAK_VALUE($a0)
    sw      $t6,SP_BREAK_PRIOR_LO($a0)
    jr      $ra
     sw     $t7,SP_BREAK_PRIOR_HI($a0)
    .org accu_sp_dma_break_sample + 0x320, 0
.Lend:
    .end accu_sp_dma_break_sample
