#include "eret_probe.h"

    .section .text.accu_eret_program,"ax",@progbits
    .set noreorder
    .set noat

    .globl accu_eret_program, accu_eret_epc, accu_eret_error_epc
    .ent accu_eret_program
accu_eret_program:
    /* a0 = observation, a1 = private cached word, a2 = test Status,
       a3 = original Status with interrupt delivery masked. */
    ll    $t0,0($a1)
     nop
    ori   $t1,$zero,ERET_CONTROL
    sc    $t1,0($a1)
     nop
    lw    $t2,0($a1)
    sw    $t0,ERET_CONTROL_LL($a0)
    sw    $t1,ERET_CONTROL_SC($a0)
    sw    $t2,ERET_CONTROL_WORD($a0)

    lui   $t0,%hi(accu_eret_epc)
    addiu $t0,$t0,%lo(accu_eret_epc)
    lui   $t1,%hi(accu_eret_error_epc)
    addiu $t1,$t1,%lo(accu_eret_error_epc)
    mtc0  $t0,$14
    mtc0  $t1,$30
    mtc0  $a2,$12
    .rept 8
    nop
    .endr
    mfc0  $t0,$12
    mfc0  $t1,$14
    mfc0  $t2,$30
     nop
     nop
    sw    $t0,ERET_STATUS_IN($a0)
    sw    $t1,ERET_EPC_IN($a0)
    sw    $t2,ERET_ERROR_EPC_IN($a0)

    /* No ordinary store is executed between this LL and the SC at the target. */
    ori   $t3,$zero,ERET_SEQUENTIAL
    ori   $t0,$zero,ERET_REPLACEMENT
    ll    $t1,0($a1)
     nop
    eret
    sw    $zero,ERET_FALLTHROUGH($a0)
    b     .Larrived
     nop

accu_eret_epc:
    b     .Larrived
     ori  $t3,$zero,ERET_FROM_EPC

accu_eret_error_epc:
    ori   $t3,$zero,ERET_FROM_ERROR_EPC

.Larrived:
    .rept 8
    nop
    .endr
    sc    $t0,0($a1)
    mfc0  $t4,$12
    mfc0  $t5,$14
    mfc0  $t6,$30
     nop
     nop
    lw    $t2,0($a1)
    sw    $t3,ERET_TARGET($a0)
    sw    $t4,ERET_STATUS_OUT($a0)
    sw    $t5,ERET_EPC_OUT($a0)
    sw    $t6,ERET_ERROR_EPC_OUT($a0)
    sw    $t1,ERET_ACROSS_LL($a0)
    sw    $t0,ERET_ACROSS_SC($a0)
    sw    $t2,ERET_ACROSS_WORD($a0)

    mtc0  $a3,$12
    .rept 8
    nop
    .endr
    jr    $ra
     nop
    .end accu_eret_program
