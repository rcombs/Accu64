#include "refresh_contention.h"

    .set noreorder
    .section .rodata.refresh_device_images,"a",@progbits
    .macro device_image name, first_poll, rdp=0
    .balign 32
    .globl \name, \name\()_end
\name:
    /* a0 is the sample, a1 the launch gate, and a2 the SP length
       register offset or the RDP command end address. */
    /* The caller warms the image before acquiring the edge and reads
       RI before entering. Keep the waiting loop and offer in one line. */
    .if \rdp
    lui     $t9,0xa430
    lui     $t8,0xa410
    ori     $t8,$t8,4
    move    $t1,$a2
    .else
    lui     $t9,0xa404
    addu    $t8,$t9,$a2
    .endif
    .if !\rdp
    ori     $t1,$zero,65535          /* 16 wrapping 4 KiB rows. */
    .endif
    mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bgez    $t3,.Llate\@
     nop
    .balign 32
.Llaunch\@:
    mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bltz    $t3,.Llaunch\@
     nop
    mfc0    $t4,$9
    sw      $t1,0($t8)
    sync
    addiu   $a1,$t4,\first_poll
    .if (. - .Llaunch\@) != 32
    .error "Refresh launch must fit in one I-cache line"
    .endif
3:  mfc0    $t2,$9
    subu    $t3,$t2,$a1
    bltz    $t3,3b
     move   $t5,$t4
    lui     $a3,1                   /* Bound the sample to 65,536 Count. */
4:  mfc0    $t2,$9
    .if \rdp
    lw      $t3,8($t9)
    .else
    lw      $t3,16($t9)
    .endif
    mfc0    $t7,$9
    .if \rdp
    andi    $t3,$t3,0x20            /* MI DP interrupt after FullSync. */
    bnez    $t3,.Lcomplete\@
     subu   $t7,$t7,$t4
    .else
    andi    $t3,$t3,0xc             /* DMA_BUSY | DMA_FULL. */
    beqz    $t3,.Lcomplete\@
     subu   $t7,$t7,$t4
    .endif
    sltu    $t3,$t7,$a3
    bnez    $t3,4b
     move   $t5,$t2
    sw      $t4,REFRESH_SAMPLE_START($a0)
    sw      $t7,REFRESH_SAMPLE_UPPER($a0)
    jr      $ra
     move   $v0,$zero
.Llate\@:
    sw      $t2,REFRESH_SAMPLE_START($a0)
    jr      $ra
     move   $v0,$zero
.Lcomplete\@:
    subu    $t5,$t5,$t4
    sw      $t4,REFRESH_SAMPLE_START($a0)
    sw      $t5,REFRESH_SAMPLE_LOWER($a0)
    sw      $t7,REFRESH_SAMPLE_UPPER($a0)
    jr      $ra
     ori    $v0,$zero,1
    .org \name + REFRESH_DEVICE_BYTES, 0
\name\()_end:
    .endm

    device_image accu_refresh_sp_dma_image, REFRESH_SP_FIRST_POLL
    device_image accu_refresh_rdp_fill_image, REFRESH_RDP_FIRST_POLL, 1
