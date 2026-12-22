#include "../../tests/rdp_dma_start/layout.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 4
    .globl bootstrap, bootstrap_end, producer, producer_end
bootstrap:
    lw      $1,INPUT_DMEM($0)
    lw      $2,INPUT_IMEM($0)
    lw      $3,INPUT_LEN($0)
    ori     $5,$0,INITIAL_ITERS
1:  addiu   $5,$5,-1
    bnez    $5,1b
     ori    $4,$0,DMEM_BYTES - 1
    mtc0    $0,$0
    mtc0    $1,$1
    mtc0    $4,$2
    ori     $5,$0,0x0400 /* SIG0: first RD_LEN has issued. */
    mtc0    $5,$4
2:  mfc0    $5,$6
    bnez    $5,2b
     ori    $6,$0,0x1000
    mtc0    $6,$4        /* SIG1: first zero BUSY read. */
    ori     $5,$0,BETWEEN_READS
3:  addiu   $5,$5,-1
    bnez    $5,3b
     nop
    ori     $5,$0,IMEM_LOCAL
    mtc0    $5,$0
    mtc0    $2,$1
    mtc0    $3,$2
    ori     $5,$0,0x4000 /* SIG2: second RD_LEN has issued. */
    mtc0    $5,$4
4:  mfc0    $5,$6
    bnez    $5,4b
     lui    $6,1
    mtc0    $6,$4        /* SIG3: second zero BUSY read. */
    .word   0x08000020   /* J to local IMEM PC 0x080. */
     nop
bootstrap_end:

/* The CPU installs this block only in the DMA source. The resident
 * instruction at PC 0x080 is BREAK and leaves the marker unset. */
producer:
    ori     $6,$0,PRODUCER_MARK
    sw      $6,OUTPUT_MARK($0)
    /* Fixed prologue before START makes the zero-BUSY publication
     * observable before the copied code offers START. */
    ori     $5,$0,PRODUCER_SETUP_ITERS
9:  addiu   $5,$5,-1
    bnez    $5,9b
     nop
    lw      $1,INPUT_START($0)
#ifdef RDP_START_NO_SUCCESSOR
    nop
#else
    mtc0    $1,$8
#endif
    ori     $1,$0,INPUT_ENDS
    ori     $7,$0,3
    or      $6,$0,$0
    or      $3,$0,$0
5:  ori     $5,$0,WORK_ITERS
    lw      $2,0($3)
6:  addiu   $5,$5,-1
    bnez    $5,6b
     addu   $6,$6,$2
    lw      $4,0($1)
#ifdef RDP_START_NO_SUCCESSOR
    nop
#else
    mtc0    $4,$9
#endif
    addiu   $7,$7,-1
    ori     $5,$0,1
    bne     $7,$5,8f
     addiu  $1,$1,4
    /* Leave room to observe and acknowledge the predecessor FullSync
     * before this producer submits its own terminal FullSync. */
    ori     $5,$0,FINAL_WAIT_ITERS
7:  addiu   $5,$5,-1
    bnez    $5,7b
     nop
8:  bnez   $7,5b
     addiu  $3,$3,8
    sw      $6,OUTPUT_SUM($0)
    break   0
     nop
producer_end:
