    .section .text.accu_eret_probe,"ax",@progbits
    .set noreorder
    .set noat
    .globl accu_eret_probe, accu_eret_epc_target, accu_eret_error_target
    .ent accu_eret_probe
accu_eret_probe:
    mfc0  $t0,$12
    ori   $t5,$t0,7
    xori  $t5,$t5,7
    /* Mask interrupt delivery before saving or changing the return addresses. */
    mtc0  $t5,$12
    nop
    nop
    nop
    dmfc0 $t1,$14
    dmfc0 $t2,$30
    lui   $t3,%hi(accu_eret_epc_target)
    addiu $t3,$t3,%lo(accu_eret_epc_target)
    lui   $t4,%hi(accu_eret_error_target)
    addiu $t4,$t4,%lo(accu_eret_error_target)
    mtc0  $t3,$14
    mtc0  $t4,$30
    or    $t5,$t5,$a2
    mtc0  $t5,$12
    move  $t6,$a3
    move  $t7,$zero
    sync
    mfc0  $v0,$12
    ll    $v1,0($a1)
    beqz  $a2,accu_eret_epc_target
     nop
    eret
    ori   $t7,$zero,1      /* Observable if the following instruction executes. */
    b     .Lresult
     move $t8,$zero        /* Fall-through witness if ERET does not jump. */

accu_eret_epc_target:
    b     .Lresult
     move $t8,$t3
accu_eret_error_target:
    move  $t8,$t4
.Lresult:
    mfc0  $t9,$12
    sc    $t6,0($a1)
    dmtc0 $t1,$14
    dmtc0 $t2,$30
    sw    $v0,0($a0)
    sw    $t9,4($a0)
    sw    $t8,8($a0)
    sw    $t7,12($a0)
    sw    $v1,16($a0)
    sw    $t6,20($a0)
    mtc0  $t0,$12
    nop
    nop
    jr    $ra
     nop
    .end accu_eret_probe
