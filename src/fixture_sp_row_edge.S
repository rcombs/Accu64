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
    .set pop
