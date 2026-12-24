/* Compare a live VI pixel with an interrupt acknowledgement at the
 * same SW site. VR4300 §§6.3.3, 6.3.6 and Appendix (CP0 hazards).
 * a0 trace, a1 gate, a2 offset to next compare, a3 optical code.
 * The enclosing C fixture masks CPU delivery, selects MI.VI alone
 * and stages the two words before calling. No stack or calls. */
    .section .rodata.vo_irq,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl vo_irq_image
vo_irq_image:
    li      $t0,0x801a2800
    addiu   $t1,$t0,.Lend-vo_irq_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    move    $t1,$zero
.Lwatch:
    /* Shift the polling loop in two-clock steps across its 15
     * residues. The second watch uses the bits above the tag. */
    andi    $t2,$a3,15
1:  bgtz    $t2,1b
     addiu  $t2,$t2,-1
    /* Eight consecutive Cause reads. The two Count reads nine
     * clocks apart recover the half tick of the first stamp.
     * A missed burst advances by 15 slots, including both branches. */
    lui     $t2,4
.Lrise:
    mfc0    $t3,$9
    mfc0    $t4,$13
    mfc0    $t5,$13
    mfc0    $t6,$13
    mfc0    $t7,$13
    mfc0    $t8,$13
    mfc0    $t9,$13
    mfc0    $v0,$13
    mfc0    $v1,$13
    mfc0    $1,$9
    andi    $t0,$v1,1024
    bnez    $t0,.Lfound
     addiu  $t2,$t2,-1
    bgtz    $t2,.Lrise
     nop
    b       .Ltimeout
     nop

.Lfound:
    sw      $t3,0($a0)
    sw      $1,4($a0)
    sw      $t4,8($a0)
    sw      $t5,12($a0)
    sw      $t6,16($a0)
    sw      $t7,20($a0)
    sw      $t8,24($a0)
    sw      $t9,28($a0)
    sw      $v0,32($a0)
    sw      $v1,36($a0)
    addu    $t0,$a1,$t3
    addu    $a2,$a2,$t3
.Loffer:
    sw      $t0,100($a0)
    lui     $t2,0xa440
    sltiu   $t4,$t1,2
    bnez    $t4,.Lgate
     addiu  $t2,$t2,16
    addiu   $t2,$t2,44
    /* Same five-slot polling loop for all destinations. */
.Lgate:
    mfc0    $t3,$9
     nop
    subu    $t3,$t3,$t0
    bltz    $t3,.Lgate
     nop
    mfc0    $t0,$9
    mfc0    $t3,$9
    sw      $zero,0($t2)
    /* No SYNC, memory accesses or branches until all eight IP2
     * samples are in registers. Clocks 16..23 from the offer stamp
     * cover the falling edge found by the coarse +2,+5,...,+23 run. */
    .rept 14
     nop
    .endr
    .irp r,$t4,$t5,$t6,$t7,$t8,$t9,$v0,$v1
    mfc0    \r,$13
    .endr
     nop
     nop
    mfc0    $1,$9
    sw      $t0,40($a0)
    sw      $t3,44($a0)
    sw      $1,48($a0)
    sw      $t4,52($a0)
    sw      $t5,56($a0)
    sw      $t6,60($a0)
    sw      $t7,64($a0)
    sw      $t8,68($a0)
    sw      $t9,72($a0)
    sw      $v0,76($a0)
    sw      $v1,80($a0)
    /* Settle even when the middle store preceded the compare. */
    sync
    addiu   $t4,$t3,320
2:  mfc0    $t5,$9
     nop
    subu    $t5,$t5,$t4
    bltz    $t5,2b
     nop
    lui     $t0,0xa440
    lui     $t2,0xa430
    lw      $t4,16($t0)
    lw      $t5,8($t2)
    mfc0    $t6,$13
    lw      $t7,12($t0)
    sw      $t4,84($a0)
    sw      $t5,88($a0)
    sw      $t6,92($a0)
    sw      $t7,96($a0)
    sw      $zero,16($t0)
    sync
    addiu   $a0,$a0,104
    addiu   $t1,$t1,1
    li      $t4,1
    bne     $t1,$t4,3f
     li     $t4,54
    /* Acknowledge near the next compare, six lines after 42. */
    sw      $t4,12($t0)
    b       .Loffer
     move   $t0,$a2
3:  li      $t4,2
    bne     $t1,$t4,.Lblank
     li     $t4,234
    sw      $t4,12($t0)
    lw      $t2,36($t0)
    lui     $t3,0xffff
    and     $t3,$t2,$t3
    li      $t4,224
    mfc0    $t5,$9
    /* Right edge digits on rows 94..97, restored on row 98.
     * CURRENT 54 to 232 takes about 265k ticks. */
    lui     $t6,6
.Ltag:
    lw      $t7,16($t0)
    mfc0    $t8,$9
    andi    $t7,$t7,1022
    subu    $t8,$t8,$t5
    sltu    $t8,$t8,$t6
    beqz    $t8,.Ltimeout
     nop
    bne     $t7,$t4,.Ltag
     andi   $t7,$a3,31
    sll     $t7,$t7,3
    addiu   $t7,$t7,430
    or      $t7,$t7,$t3
    li      $t8,232
    beq     $t4,$t8,.Lwide
     srl    $a3,$a3,5
    sw      $t7,36($t0)
    lw      $t9,36($t0)
    bne     $t7,$t9,.Ltimeout
     addiu  $t4,$t4,2
    b       .Ltag
     nop
.Lwide:
    sw      $t2,36($t0)
    lw      $t9,36($t0)
    beq     $t2,$t9,.Lwatch
     nop
    b       .Ltimeout
     nop
.Lblank:
    lw      $t4,16($t0)
    mfc0    $t5,$9
    andi    $t4,$t4,1022
    subu    $t5,$t5,$t3
    lui     $t6,1
    sltu    $t5,$t5,$t6
    beqz    $t5,.Ltimeout
     sltiu  $t5,$t4,256
    bnez    $t5,.Lblank
     nop
    sw      $t4,0($a0)
    jr      $ra
     lw     $v0,0($t0)
.Ltimeout:
    jr      $ra
     move   $v0,$zero
    .balign 32
.Lend:
    .space 2048-(.-vo_irq_image)
    .set pop
