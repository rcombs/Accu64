#include "../../tests/rsp_scalar_imem_dma/layout.h"

    .section .rodata.rsp_scalar_imem_dma,"a",@progbits
    .balign 8
    .set push
    .set noreorder
    .set noat

    .globl producer, scalar_load, terminal_loop, stopped, producer_end
producer:
    lw      $3, INPUT_BASE($zero)
    lw      $4, INPUT_MASK($zero)
scalar_load:
    lw      $2, INPUT_WORD + 2($zero)
    nop
    sw      $2, OUTPUT_RAW($zero)

    /* Keep all scalar results within the private, 16-slot source arena. */
    srl     $5, $2, 16
    xor     $5, $5, $2
    and     $5, $5, $4
    sll     $5, $5, 12
    addu    $3, $3, $5
    ori     $6, $zero, IMEM_START
    ori     $7, $zero, DMA_LENGTH
    sw      $6, OUTPUT_LOCAL($zero)
    sw      $3, OUTPUT_DRAM($zero)
    sw      $7, OUTPUT_LEN($zero)
    mtc0    $6, $0
    mtc0    $3, $1
    mtc0    $7, $2
1:
    mfc0    $8, $6
    bnez    $8, 1b
     nop
    ori     $8, $zero, DONE_TAG
    sw      $8, OUTPUT_DONE($zero)
terminal_loop:
2:
    mfc0    $8, $4
    andi    $8, $8, 0x80
    beqz    $8, 2b
     nop
    ori     $8, $zero, 2
    mtc0    $8, $4           /* Self-HALT after the CPU ends the aperture. */
stopped:
    nop
producer_end:
    .set pop
