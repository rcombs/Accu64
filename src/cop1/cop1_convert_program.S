    .section .text.accu_cop1_convert_program,"ax",@progbits
    .set noreorder

    .globl accu_convert_trunc, accu_convert_site
    .ent accu_convert_trunc
accu_convert_trunc:
    ctc1    $a1,$31
    mtc1    $a0,$f0
    lui     $t0,0x1357
    ori     $t0,$t0,0x9bdf
    mtc1    $t0,$f2
accu_convert_site:
    trunc.w.s $f2,$f0
    cfc1    $t0,$31
    mfc1    $t1,$f0
    mfc1    $v0,$f2
    sw      $t0,0($a2)
    jr      $ra
     sw     $t1,4($a2)
    .end accu_convert_trunc
