#include "rsp_wide_imem.h"

    .section .rodata.accu64.after_timing.rsp_wide_imem,"a",@progbits
    .set noreorder
    .set noat
    .balign 8
    .globl accu_wide_imem_begin, accu_wide_imem_halted, accu_wide_imem_end
    .globl accu_wide_imem_offer
accu_wide_imem_begin:
    lw      $1,WIDE_IMEM_SOURCE($0)
    ori     $2,$0,WIDE_IMEM_LOCAL
    ori     $3,$0,WIDE_IMEM_LENGTH-1
    ori     $4,$0,32
1:  addiu   $4,$4,-1
    bne     $4,$0,1b
     nop
    mtc0    $2,$0
    mtc0    $1,$1
    ori     $5,$0,0x0400
    ori     $6,$0,0x1000
    mtc0    $5,$4                 /* SIG0, immediately before RD_LEN. */
accu_wide_imem_offer:
    mtc0    $3,$2
    mtc0    $6,$4                 /* SIG1, immediately after RD_LEN. */
2:  mfc0    $7,$6
    bne     $7,$0,2b
     addiu  $4,$4,1
    sw      $4,WIDE_IMEM_WORK($0)
    ori     $5,$0,0x4010
    mtc0    $5,$4                 /* SIG2 and MI.SP after the first zero BUSY read. */
3:  mfc0    $7,$4
    andi    $7,$7,0x0400          /* SIG3 from CPU after the aperture. */
    beq     $7,$0,3b
     nop
    ori     $5,$0,2
    mtc0    $5,$4                 /* Halt without BREAK. */
accu_wide_imem_halted:
    nop
accu_wide_imem_end:
    .if (accu_wide_imem_end-accu_wide_imem_begin) > (WIDE_IMEM_LOCAL & 0xfff)
    .error "The resident issuer overlaps the IMEM transfer"
    .endif

    .section .rodata.accu64.after_scopes.final.3.sp_row,"a",@progbits
    .balign 8
    .globl accu_wide_row_rsp, accu_wide_row_rsp_offer, accu_wide_row_rsp_halted, accu_wide_row_rsp_end
accu_wide_row_rsp:
    lw      $1,WIDE_IMEM_SOURCE($0)
    ori     $2,$0,WIDE_ROW_LOCAL
    ori     $3,$0,WIDE_ROW_LENGTH-1
    mtc0    $2,$0
    mtc0    $1,$1
    ori     $5,$0,0x0400
    ori     $6,$0,0x1000
    mtc0    $5,$4
accu_wide_row_rsp_offer:
    mtc0    $3,$2
    mtc0    $6,$4
1:  mfc0    $7,$6
    bnez    $7,1b
     nop
    /* Both RSP-local words must be visible before the completion marker. */
    lw      $8,WIDE_ROW_LOCAL($0)
    lw      $9,WIDE_ROW_LOCAL+4($0)
    sw      $8,WIDE_ROW_COPIED($0)
    sw      $9,WIDE_ROW_COPIED+4($0)
    ori     $5,$0,0x4010
    mtc0    $5,$4
2:  mfc0    $7,$4
    andi    $7,$7,0x0400
    beqz    $7,2b
     nop
    ori     $5,$0,2
    mtc0    $5,$4
accu_wide_row_rsp_halted:
    nop
accu_wide_row_rsp_end:
