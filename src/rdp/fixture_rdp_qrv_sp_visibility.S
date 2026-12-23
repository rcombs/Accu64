#define QDR_SP_SCOPE
#define accu_qdr_code accu_qsv_code
#define accu_qdr_end accu_qsv_end
#define accu_qdr_offer accu_qsv_offer
#define accu_qdr_lw accu_qsv_unused_lw
#define accu_qdr_marker accu_qsv_marker
#include "fixture_rdp_queued_refill.S"

    .set push
    .set noreorder
    .section .rodata,"a",@progbits
    .balign 4
    .globl accu_qsv_rsp, accu_qsv_rsp_offer, accu_qsv_rsp_break, accu_qsv_rsp_end
accu_qsv_rsp:
    lw      $8,0($zero)
    lw      $9,4($zero)
    lw      $10,8($zero)
    lw      $11,12($zero)
    lw      $12,16($zero)
    ori     $13,$zero,QSV_DEST
    ori     $14,$zero,7
    mtc0    $13,$0
    mtc0    $8,$1
1:  addiu   $9,$9,-1
    bnez    $9,1b
     nop
    mtc0    $10,$4
accu_qsv_rsp_offer:
    mtc0    $14,$2
    mtc0    $11,$4
2:  mfc0    $15,$6
    bnez    $15,2b
     nop
    mtc0    $12,$4
accu_qsv_rsp_break:
    break
     nop
accu_qsv_rsp_end:
    .set pop
