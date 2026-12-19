    .section .rodata.accu64.after_scopes.final.123.sp_short_predecessor,"a",@progbits
    .balign 32
    .globl accu_short_previous, accu_short_previous_end
accu_short_previous:
    /* VR4300 User's Manual §6.3.3. Gate the same release PC from
       a sampled RI bank edge. The CPU and SP primers both read
       the same qword after the clean CPU target has been primed. */
    lui     $t7,0xa470
    mfc0    $v0,$9
    li      $a3,ROW_EDGE_LIMIT
    lw      $v1,ROW_TIMEOUT_PC($s0)
1:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$v0
    sltu    $t4,$t4,$a3
    beqz    $t4,8f
     sll    $t4,$t2,15
    bltz    $t4,1b
     nop
2:  move    $s6,$t0
    move    $t9,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$v0
    sltu    $t4,$t4,$a3
    beqz    $t4,8f
     sll    $t4,$t2,15
    bgez    $t4,2b
     nop
    sw      $s6,ROW_EDGE_LO($s0)
    sw      $t1,ROW_EDGE_HI($s0)
    sw      $t9,ROW_RI_LO($s0)
    sw      $t2,ROW_RI_HI($s0)
    sw      $t2,SHORT_LAUNCH_RI($s0)
    addiu   $t1,$t1,ROW_RELEASE_AGE
    addiu   $t3,$t1,-OWN_PRIME_LEAD
    li      $a3,0xa0000000|SHORT_DEMAND
    lui     $t7,0xa404
    lw      $a2,OWN_SOURCE($s0)
    lw      $a1,OWN_FIRST($s0)
    lw      $a0,OWN_LAST($s0)
3:  mfc0    $t0,$9
    subu    $t2,$t0,$t3
    bltz    $t2,3b
     nop
    lw      $t2,0($a3)
    xor     $t2,$t2,$zero
    mfc0    $t4,$9
    sw      $t0,SHORT_PRIME_REPORT($s0)
    sw      $t4,SHORT_PRIME_REPORT+4($s0)
    sw      $t2,SHORT_PRIME_REPORT+12($s0)

    /* Each history executes every real request. Swapping which
       client owns each slot leaves the SP registers configured
       identically before the measured release. SP local data is
       checked later, which keeps the quiet gap free of RDRAM. */
    addiu   $t9,$s0,OWN_STAMPS
    move    $a3,$a1
4:  sra     $t2,$a3,2
    subu    $t3,$t1,$t2
5:  mfc0    $t0,$9
    subu    $t2,$t0,$t3
    bltz    $t2,5b
     nop
    andi    $t2,$a3,3
    xori    $t4,$t2,2
    beqz    $t4,.Lown_dpc
     nop
    bnez    $t2,6f
     nop
    ld      $t2,0($a2)
    xor     $t2,$t2,$zero
    mfc0    $t4,$9
    sw      $t2,SHORT_PRIME_REPORT+8($s0)
    move    $t3,$t4
    b       7f
     addiu  $t5,$t0,4
6:  ori     $t2,$zero,7
    sw      $t2,8($t7)
    sync
    mfc0    $t5,$9
    move    $t3,$t5
.Lown_busy:
    mfc0    $t6,$9
    lw      $t2,24($t7)
    mfc0    $t4,$9
    beqz    $t2,7f
     nop
    subu    $t2,$t4,$t0
    sltiu   $t2,$t2,OWN_SP_LIMIT
    bnez    $t2,.Lown_busy
     move   $t3,$t6
    b       8f
     nop
.Lown_dpc:
    lui     $v0,0xa410
    sll     $t2,$a2,9
    srl     $t2,$t2,9
    addiu   $t2,$t2,8
    sw      $t2,4($v0)
    sync
    mfc0    $t5,$9
    move    $t3,$t5
.Lown_current:
    mfc0    $t6,$9
    lw      $t8,8($v0)
    mfc0    $t4,$9
    beq     $t8,$t2,7f
     nop
    subu    $t8,$t4,$t0
    sltiu   $t8,$t8,OWN_SP_LIMIT
    bnez    $t8,.Lown_current
     move   $t3,$t6
    b       8f
     nop
7:  sw      $t0,0($t9)
    sw      $t5,4($t9)
    sw      $t3,8($t9)
    sw      $t4,12($t9)
    beq     $a3,$a0,.Lown_release
     addiu  $t9,$t9,16
    bne     $a3,$a1,4b
     move   $a3,$a0
    lw      $t2,OWN_MIDDLE($s0)
    bnez    $t2,4b
     move   $a3,$t2
    b       4b
     move   $a3,$a0
.Lown_release:
    lw      $v1,ROW_RELEASE_PC($s0)
9:  mfc0    $s6,$9
    subu    $t2,$s6,$t1
    bltz    $t2,9b
     nop
8:  jr      $v1
     nop
accu_short_previous_end:
