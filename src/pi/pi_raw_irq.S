    .set noreorder
    .set nomacro

    .section .text.accu64.aligned_tail.pi_raw_irq,"ax",@progbits
    .p2align 5
    .globl accu_pi_raw_irq
    .ent accu_pi_raw_irq
    #include "pi_raw_irq.inc"

    /* a0: MI pending register, a1: last clear Count,
       a2: last Count before the deadline, a3: output bracket.
       The deadline is less than 2^31 ticks away. */
    pi_raw_poll accu_pi_raw_irq

    andi  $t1,$v0,0x10
    beqz  $t1,.Ltimeout
     nop
    sw    $a1,0($a3)
    jr    $ra
     sw   $t2,4($a3)
.Ltimeout:
    jr    $ra
     move $v0,$zero
    .end accu_pi_raw_irq
