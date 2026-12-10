    .set noreorder
    .set nomacro

    .section .text.accu64.aligned_tail.pi_raw_irq,"ax",@progbits
    .p2align 5
    .globl accu_pi_raw_irq
    .ent accu_pi_raw_irq

    /* a0: MI pending register, a1: last clear Count,
       a2: last Count before the deadline, a3: output bracket.
       The deadline is less than 2^31 ticks away. */
accu_pi_raw_irq:
    mfc0  $t0,$9
    lw    $v0,0($a0)
    sll   $t1,$v0,27           /* MI.PI in the sign bit. */
    mfc0  $t2,$9
    subu  $t3,$a2,$t0          /* Sign bit set when the deadline has passed. */
    or    $t1,$t1,$t3
    bgezl $t1,accu_pi_raw_irq
     move $a1,$t0              /* Only a continuing clear poll updates lo. */
.Lpoll_end:
    /* Keep both Count reads and the load in one line. Read the closing
       Count before the branch so a cold exit cannot delay the stamp. */
    .if .Lpoll_end - accu_pi_raw_irq != 32
    .error "PI IRQ polling loop must occupy one 32-byte I-cache line"
    .endif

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
