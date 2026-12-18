#include "refresh_contention.h"

    .set noreorder
    .section .rodata.refresh_sp_dma_image,"a",@progbits
    .balign 32
    .globl accu_refresh_sp_dma_image, accu_refresh_sp_dma_image_end
accu_refresh_sp_dma_image:
    /* a0 is the output sample, a1 the Count launch gate and a2 the length register offset. */
    li      $t0,REFRESH_SP_DMA_CODE
    addiu   $t1,$t0,REFRESH_SP_DMA_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* Read RI shortly before launch. Keep both visits at one Count
       gate even when the RI access itself takes different time. */
    addiu   $a3,$a1,-64
1:  mfc0    $t2,$9
    subu    $t3,$t2,$a3
    bltz    $t3,1b
     nop
    lui     $t9,0xa404
    addu    $t8,$t9,$a2
    lui     $t0,0xa470
    lw      $a2,16($t0)
    ori     $t1,$zero,65535
    mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bgez    $t3,.Llate
     nop
2:  mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bltz    $t3,2b
     nop
    mfc0    $t4,$9
    sw      $t1,0($t8)               /* 16 wrapping 4 KiB rows. */
    sync
    addiu   $a1,$t4,REFRESH_SP_FIRST_POLL
3:  mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bltz    $t3,3b
     move   $t5,$t4
    lui     $a3,1                   /* Bound the sample to 65,536 Count. */
4:  mfc0    $t2,$9
    lw      $t3,16($t9)
    mfc0    $t7,$9
    andi    $t3,$t3,0xc             /* DMA_BUSY | DMA_FULL. */
    beqz    $t3,.Lcomplete
     subu   $t7,$t7,$t4
    sltu    $t3,$t7,$a3
    bnez    $t3,4b
     move   $t5,$t2
    sw      $t4,REFRESH_SAMPLE_START($a0)
    sw      $t7,REFRESH_SAMPLE_UPPER($a0)
    jr      $ra
     move   $v0,$zero
.Llate:
    sw      $t2,REFRESH_SAMPLE_START($a0)
    jr      $ra
     move   $v0,$zero
.Lcomplete:
    subu    $t5,$t5,$t4
    sw      $t4,REFRESH_SAMPLE_START($a0)
    sw      $t5,REFRESH_SAMPLE_LOWER($a0)
    sw      $t7,REFRESH_SAMPLE_UPPER($a0)
    sw      $a2,REFRESH_SAMPLE_BEFORE($a0)
    jr      $ra
     ori    $v0,$zero,1
    .org accu_refresh_sp_dma_image + REFRESH_SP_DMA_BYTES, 0
accu_refresh_sp_dma_image_end:
