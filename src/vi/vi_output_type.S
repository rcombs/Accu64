/* Does a reserved pixel type contend for RDRAM? Use the #2717
 * dependent load/XOR/Count/stamp cadence after a bounded wait
 * for CURRENT. VR4300 UM §§6.3.3, 19.1. No stack, calls or data reads
 * other than the sampled registers and the uncached witness.
 * a0 = one 16-byte aligned record, a1 = KSEG1 witness address.
 * Nonzero a2 selects the band worker (outer CTRL in a2, inner in a3).
 * Otherwise a3 selects the starting CURRENT, zero for stopped VI. */
    .section .rodata.vo_type,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vo_type_image
vo_type_image:
    li      $t0,0x801a2800
    addiu   $t1,$t0,.Lend-vo_type_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    bnez    $a2,.Lband
     nop
    /* Warm all 82 cache lines, including both ends of the trace. */
    move    $t0,$a0
    addiu   $t1,$a0,1312
2:  sw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t2,0xa440
    lui     $t3,0xa430
    /* See two consecutive lines so the first match dates an edge
     * even on entry partway through the requested line. Bound both
     * polls together. A stopped VI uses one immediate CURRENT read. */
    mfc0    $t8,$9
    lui     $t9,16
    beqz    $a3,.Lcurrent
     addiu  $t6,$a3,-2
.Lpoll:
    mfc0    $t5,$9
    lw      $t4,16($t2)
    andi    $t4,$t4,1022
    beq     $t4,$t6,.Lmatch
     subu   $t0,$t5,$t8
    sltu    $t0,$t0,$t9
    bnez    $t0,.Lpoll
     nop
    jr      $ra
     move   $v0,$zero
.Lmatch:
    bne     $t6,$a3,.Lpoll
     move   $t6,$a3
    b       .Lstart
     nop
.Lcurrent:
    mfc0    $t5,$9
    lw      $t4,16($t2)
.Lstart:
    sw      $t5,28($a0)
    move    $t5,$zero
    li      $t6,320
    move    $t7,$a0
    mfc0    $t8,$9
3:  lw      $t0,0($a1)
    xor     $t5,$t5,$t0
    mfc0    $t1,$9
    sw      $t1,32($t7)
    addiu   $t6,$t6,-1
    bnez    $t6,3b
     addiu  $t7,$t7,4
    mfc0    $t9,$9
    lw      $t0,16($t2)
    lw      $t1,8($t3)
    lw      $t6,0($t2)
    sw      $t4,0($a0)
    sw      $t8,4($a0)
    sw      $t9,8($a0)
    sw      $t0,12($a0)
    sw      $t1,16($a0)
    sw      $t6,20($a0)
    sw      $t5,24($a0)
    jr      $ra
     li     $v0,1
/* Change just the pixel type on the two selected lines. Clear
 * MI.VI on entry, check it either side of compare 240, then restore
 * the outer type. Bounded polls also handle a halted counter. */
.Lband:
    lui     $t2,0xa440
    lui     $t3,0xa430
    mfc0    $t8,$9
    lui     $t9,24
    .macro  vt_wait line
    li      $t1,\line
1:  lw      $t0,16($t2)
    andi    $t0,$t0,1022
    beq     $t0,$t1,2f
     mfc0   $t4,$9
    subu    $t4,$t4,$t8
    sltu    $t4,$t4,$t9
    bnez    $t4,1b
     nop
    jr      $ra
     move   $v0,$zero
2:
    .endm
    vt_wait 160
    sw      $a3,0($t2)
    sw      $zero,16($t2)
    sync
    lw      $t5,0($t2)
    sw      $t4,0($a0)
    sw      $t5,4($a0)
    vt_wait 232
    lw      $t5,8($t3)
    sw      $t5,8($a0)
    vt_wait 248
    lw      $t5,8($t3)
    sw      $t5,12($a0)
    vt_wait 320
    sw      $a2,0($t2)
    sync
    lw      $t5,0($t2)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    jr      $ra
     li     $v0,1
    .purgem vt_wait
    .balign 32
.Lend:
    .space 2048-(.-vo_type_image)
    .set pop
