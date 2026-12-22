    .set noreorder
    .section .text.accu_pi_cause_poll,"ax",@progbits
    .balign 32
    .globl accu_pi_cause_poll
    .ent accu_pi_cause_poll
accu_pi_cause_poll:
    /* a0: witness, a1: tap deadline, a2: timeout, a3: KSEG1 word or zero.
       Cause.IP2 is the only interrupt signal examined inside the aperture.
       The caller has cleared Status.IE and enabled just PI in MI_MASK. */
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $t0,$zero           /* Last clear Count and Cause. */
    move    $t3,$zero
    move    $t1,$zero           /* First set Count and Cause. */
    move    $t2,$zero

1:  mfc0    $t4,$9
    mfc0    $t5,$13
    andi    $t6,$t5,0x400
    bnez    $t6,2f
     subu   $t7,$t4,$a1
    move    $t0,$t4
    bltz    $t7,1b
     move   $t3,$t5
    b       4f
     nop
2:  mfc0    $t1,$9
    move    $t2,$t5
3:  mfc0    $t4,$9
    subu    $t7,$t4,$a1
    bltz    $t7,3b
     nop

4:  beqz    $a3,6f
     nop
    .macro tap read
    mfc0    $s0,$9
    mfc0    $s1,$13
    mfc0    $s2,$9
    .if \read
    lw      $t8,0($a3)
    .else
    or      $t8,$zero,$zero
    .endif
    xor     $t8,$t8,$zero       /* Consume the word before the closing Count. */
    mfc0    $s3,$9
    mfc0    $s4,$13
    mfc0    $s5,$9
    .endm
    tap 1
    b       7f
     nop
6:  tap 0

7:  bnez    $t2,10f
     andi   $t6,$s1,0x400
    bnez    $t6,8f
     nop
    move    $t0,$s0
    andi    $t6,$s4,0x400
    bnez    $t6,9f
     move   $t3,$s1
    move    $t0,$s3
    move    $t3,$s4

11: mfc0    $t4,$9
    mfc0    $t5,$13
    andi    $t6,$t5,0x400
    bnez    $t6,12f
     subu   $t7,$t4,$a2
    move    $t0,$t4
    bltz    $t7,11b
     move   $t3,$t5
    b       10f
     nop
12: mfc0    $t1,$9
    b       10f
     move   $t2,$t5
8:  move    $t1,$s2
    b       10f
     move   $t2,$s1
9:  move    $t1,$s5
    move    $t2,$s4
10: sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t3,8($a0)
    sw      $t2,12($a0)
    sw      $s0,16($a0)
    sw      $s1,20($a0)
    sw      $s2,24($a0)
    sw      $t8,28($a0)
    sw      $s3,32($a0)
    sw      $s4,36($a0)
    sw      $s5,40($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .end accu_pi_cause_poll
    .balign 32
    .globl accu_pi_cause_poll_end
accu_pi_cause_poll_end:
