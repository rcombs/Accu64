#include "../../tests/sp_fifo_address/layout.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 8
    .globl producer, producer_end

    /* Capture the current owner. Writes to the address registers below
       never have a matching length write after the queued offer. */
    .macro observe out
    mfc0    $12,$4
    mfc0    $13,$0
    mfc0    $14,$1
    mfc0    $15,$2
    mfc0    $16,$3
    sw      $12,\out+0($0)
    sw      $13,\out+4($0)
    sw      $14,\out+8($0)
    sw      $15,\out+12($0)
    sw      $16,\out+16($0)
    .endm

    /* #1426. stage() in sp_fifo_address.inc puts the inputs in DMEM.
       The RSP issues both transfers. In the MTC0 instructions below the
       second operand selects MEM_ADDR ($0), DRAM_ADDR ($1), RD_LEN ($2)
       or WR_LEN ($3). */
producer:
    lw      $1,IN_PRIMARY($0)
    lw      $2,IN_OLD_MEM($0)
    lw      $3,IN_OLD_DRAM($0)
    lw      $4,IN_NEW_MEM($0)
    lw      $5,IN_NEW_DRAM($0)
    lw      $6,IN_REWRITE($0)

    /* Keep the DMA engine busy with 256 eight-byte rows into lower IMEM.
       This program starts at offset 0x800, just beyond the last row. */
    ori     $7,$0,0x1000
    lui     $8,(PRIMARY_LEN >> 16)
    ori     $8,$8,(PRIMARY_LEN & 0xffff)
    mtc0    $7,$0
    mtc0    $1,$1
    mtc0    $8,$2

    /* Let the primary leave the admission slot before offering the write. */
0:  mfc0    $9,$4
    andi    $9,$9,8
    bnez    $9,0b
     nop

    /* Stage the original source and destination. Writing zero to WR_LEN
       queues the minimum transfer of eight bytes. */
    mtc0    $2,$0
    mtc0    $3,$1
    observe OUT_BEFORE
    mtc0    $0,$3          /* One eight-byte outgoing row. */
    observe OUT_QUEUED

    /* Mode bit 0 replaces the SP source, bit 1 the RDRAM destination.
       The delay slot extracts bit 1 on either path. No second WR_LEN
       follows, so any redirection would affect the queued write. */
    andi    $7,$6,1
    beqz    $7,1f
     andi   $8,$6,2
    mtc0    $4,$0
1:  beqz    $8,2f
     nop
    mtc0    $5,$1
2:  observe OUT_REWRITTEN

    /* Wait for DMA_BUSY to clear, then hold here until the CPU has
       inspected both destinations and sets SIG0 to allow BREAK. */
3:  mfc0    $9,$6
    bnez    $9,3b
     nop

    ori     $9,$0,DONE_TAG
    sw      $9,OUT_DONE($0)
    ori     $9,$0,0x1000   /* Signal 1 reports drain without raising MI.SP. */
    mtc0    $9,$4

4:  mfc0    $9,$4
    andi    $9,$9,0x80
    beqz    $9,4b
     nop
    break   0
     nop
    .balign 8
producer_end:
