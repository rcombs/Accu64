#include "sp_blocked_release_layout.h"

    .set push
    .set noreorder
    .section .rodata.sp_blocked_release_images,"a",@progbits
    .balign 16
    .globl sbr_rsp, sbr_rsp_end, sbr_break, sbr_dma, sbr_end, sbr_busy, sbr_signal, sbr_tap_end, sbr_tap_status
sbr_rsp:
    sw      $8,SBR_SAVE($zero)
    sw      $9,SBR_SAVE+4($zero)
    sw      $10,SBR_SAVE+8($zero)
    sw      $11,SBR_SAVE+12($zero)
    lw      $8,SBR_LENGTH($zero)
    lw      $9,SBR_END($zero)
    ori     $10,$zero,SBR_UNTAPPED
    sw      $12,SBR_SAVE+16($zero)
    ori     $12,$zero,SBR_CLEAR_SIG2
    .org sbr_rsp+4*SBR_CLOCK_SLOT
    mfc0    $11,$12            /* Read DPC_CLOCK before the CPU or DMA offer. */

    /* Only IMEM and registers are live from slot 56 through the
       probe grid. The CPU load cannot delay a witness via DMEM traffic. */
    .org sbr_rsp+4*SBR_TAIL
    mfc0    $12,$12             /* Read DPC_CLOCK again after the release window. */
    nop
    nop
    sw      $12,SBR_CLOCK($zero)
    sw      $11,SBR_REFERENCE($zero)
    sw      $10,SBR_TAP($zero)
    lw      $8,SBR_SAVE($zero)
    lw      $9,SBR_SAVE+4($zero)
    lw      $10,SBR_SAVE+8($zero)
    lw      $11,SBR_SAVE+12($zero)
    lw      $12,SBR_SAVE+16($zero)
sbr_break:
    break
     nop
sbr_rsp_end:

    /* SGI RSP Programmer's Guide chapter 4, SP and DPC COP0 registers. */
sbr_dma:
    mtc0    $8,$2
sbr_end:
    mtc0    $9,$9
sbr_busy:
    mfc0    $10,$6
sbr_signal:
    mtc0    $12,$4
sbr_tap_end:
    mfc0    $10,$9
sbr_tap_status:
    mfc0    $10,$4

    /* Replacements for the two named slots in the copied CPU control.
       The original runner and its PCs are shared with #2689. */
    .globl sbr_control_seed, sbr_control_offer
sbr_control_seed:
    ori     $v1,$zero,SBR_SET_SIG2
sbr_control_offer:
    sw      $v1,0($a2)
    .set pop
