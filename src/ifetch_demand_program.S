    .section .text.accu_ifetch_measure,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_ifetch_measure, accu_ifetch_count_start, accu_ifetch_measure_end
    .ent accu_ifetch_measure
accu_ifetch_measure:
    lui   $t3,%hi(accu_ifetch_count_start)
    addiu $t3,$t3,%lo(accu_ifetch_count_start)
    cache 0x14,0($t3)
    cache 0x14,32($t3)
    cache 0x10,-32($a0)
    cache 0x14,-32($a0)
    cache 0x10,32($a0)
    cache 0x14,32($a0)
    cache 0x10,0($a0)
    bnez  $a2,.Lmeasure
     nop
    cache 0x14,0($a0)
.Lmeasure:
    sync
    .balign 32
accu_ifetch_count_start:
    mfc0  $t0,$9
    nop
    nop
    jalr  $t2,$a1         /* The generated target returns through $t2. */
     nop
    mfc0  $t1,$9
    nop
    nop
    sw    $t0,0($a3)
    sw    $t1,4($a3)
    sw    $v0,8($a3)
    jr    $ra
     nop
accu_ifetch_measure_end:
    .end accu_ifetch_measure
