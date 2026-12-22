#include "sp_row_edge_layout.h"
#include "sp_row_width_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.130.sp_row_edge,"a",@progbits
    .balign 16
    .globl accu_rwe_scalar, accu_rwe_scalar_offer, accu_rwe_scalar_break, accu_rwe_scalar_end
accu_rwe_scalar:
    lw      $s0,RWS_ADDRESS($zero)
    lw      $s1,RWS_LENGTH($zero)
    lw      $s2,RWS_COUNT($zero)
    ori     $s3,$zero,RWE_SCALAR_DELAY
    ori     $s4,$zero,RWE_SCALAR_STRIDE
    ori     $s5,$zero,RWE_SCALAR_LOCAL-1
    ori     $s6,$zero,RWE_SCALAR_LOCAL
    nop
    nop
.Lrow:
    move    $t0,$s3
    mtc0    $s6,$0
    mtc0    $s0,$1
accu_rwe_scalar_offer:
    mtc0    $s1,$2
.Ldelay:
    addiu   $t0,$t0,-1
    bnez    $t0,.Ldelay
     nop
    xori    $s0,$s0,1024
    addu    $s6,$s6,$s4
    and     $s6,$s6,$s5
    ori     $s6,$s6,RWE_SCALAR_LOCAL
    addiu   $s2,$s2,-1
    bnez    $s2,.Lrow
     nop
    lw      $t0,RWS_COUNT($zero)
    sw      $t0,RWS_DONE($zero)
accu_rwe_scalar_break:
    break   0
     nop
accu_rwe_scalar_end:

    .section .rodata.accu64.after_scopes.final.133.sp_local_tap,"a",@progbits
    .balign 16
    .globl accu_slt_worker, accu_slt_stride, accu_slt_offer, accu_slt_break, accu_slt_end
accu_slt_worker:
    lw      $s0,RWS_ADDRESS($zero)
    lw      $s1,RWS_LENGTH($zero)
    lw      $s2,RWS_COUNT($zero)
    ori     $s3,$zero,RWE_SCALAR_DELAY
accu_slt_stride:
    ori     $s4,$zero,RWE_SCALAR_STRIDE
    ori     $s5,$zero,RWE_SCALAR_LOCAL-1
    ori     $s6,$zero,RWE_SCALAR_LOCAL
    nop
    nop
.Ltap_row:
    move    $t0,$s3
    mtc0    $s6,$0
    mtc0    $s0,$1
accu_slt_offer:
    mtc0    $s1,$2
    .rept SLT_DELAY_SLOTS
    nop
    .endr
    xori    $s0,$s0,1024
    addu    $s6,$s6,$s4
    and     $s6,$s6,$s5
    ori     $s6,$s6,RWE_SCALAR_LOCAL
    addiu   $s2,$s2,-1
    bnez    $s2,.Ltap_row
     nop
    lw      $t0,RWS_COUNT($zero)
    sw      $t0,RWS_DONE($zero)
accu_slt_break:
    break   0
     nop
accu_slt_end:
    .set pop
