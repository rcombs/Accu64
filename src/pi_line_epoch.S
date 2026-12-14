    .set noreorder
    .set nomacro

    .section .text.accu64.aligned_tail.pi_line_epoch,"ax",@progbits
    .p2align 5
    .globl accu_pi_line_epoch
    .ent accu_pi_line_epoch

    /* a0: VI halfline, a1: timeout in Count, a2: epoch output.
       Match the qualified warm wait_line/return instruction sequence, with
       a NOP replacing the caller's cached return-address load. Prefill the
       polling and positive-exit paths before observing the line: neither
       an instruction fill nor cached state may delay the epoch. */
accu_pi_line_epoch:
    lui   $t4,%hi(.Lreturned)
    addiu $t4,$t4,%lo(.Lreturned)
    lui   $t5,%hi(accu_pi_line_epoch_hot)
    addiu $t5,$t5,%lo(accu_pi_line_epoch_hot)
    cache 0x14,0($t5)
    cache 0x14,32($t5)
    cache 0x14,64($t5)
    mfc0  $t0,$9
    lui   $t1,0xa440
    b     accu_pi_line_epoch_hot
     nop

    .p2align 5
    .globl accu_pi_line_epoch_hot,accu_pi_line_epoch_hot_end
accu_pi_line_epoch_hot:
    lw    $t2,16($t1)
    andi  $t2,$t2,0x3fe
    beq   $t2,$a0,.Lfound
     nop
    mfc0  $t2,$9
    subu  $t2,$t2,$t0
    sltu  $t2,$t2,$a1
    bnez  $t2,accu_pi_line_epoch_hot
     nop
    jr    $ra
     move $v0,$zero
.Lfound:
    /* Original wait_line success: JR with its true result in the delay
       slot, then the caller's untaken failure branch and warm load. */
    jr    $t4
     li   $v0,1
.Lreturned:
    beqz  $v0,.Lreturn
     nop
    mfc0  $t3,$9
    sw    $t3,0($a2)
.Lreturn:
    jr    $ra
     nop
accu_pi_line_epoch_hot_end:
    .if accu_pi_line_epoch_hot_end - accu_pi_line_epoch_hot > 96
    .error "PI polling and epoch exit exceed their complete I-cache prefill"
    .endif
    .end accu_pi_line_epoch
