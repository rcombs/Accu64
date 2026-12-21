    .balign 32
.Llaunch:
    mfc0    $t0,$9
    move    $s4,$t0
    lw      $s5,16($s2)
    li      $t9,2000000
.Lpoll:
    mfc0    $t4,$9
    lw      $v1,16($s2)
    andi    $t1,$v1,0x3fe
#ifdef ZERO_FIRST_STORE_COMPARE
    xor     $t1,$t1,$a3
    beqz    $t1,.Lcompare_arm
     nop
#else
#ifdef ZERO_PHASE_BEAM_ARGUMENTS
    xor     $t1,$t1,$a2
#else
    xori    $t1,$t1,HALF_LINE
#endif
    bnez    $t1,.Lnext
     andi   $t1,$s5,0x3fe
#ifdef ZERO_PHASE_BEAM_ARGUMENTS
    xor     $t1,$t1,$a3
#else
    xori    $t1,$t1,HALF_LINE-2
#endif
    beqz    $t1,.Ledge
     nop
#endif
.Lnext:
    move    $s5,$v1
    subu    $t1,$t4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Lpoll
     move   $s4,$t4
    b       .Lreturn
     li     $v0,1
#ifdef ZERO_FIRST_STORE_COMPARE
.Lcompare_arm:
    /* Establish the previous halfline with the beam, then hold the
     * observation in Cause until the programmed VI compare arrives. */
    move    $s5,$v1
    mfc0    $t1,$13
    andi    $t1,$t1,0x400
    bnez    $t1,.Lreturn
     li     $v0,1
    mfc0    $s4,$9
.Lcompare_poll:
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    /* Alternate the lower stamps so each negative observation can
     * flow straight into the next Count read. */
    .macro  compare_sample lower,edge
    mfc0    \lower,$9
    mfc0    $t1,$13
    mfc0    $t5,$9
    andi    $t1,$t1,0x400
    bnez    $t1,\edge
     nop
    .endm
    compare_sample $t4,.Ledge
    compare_sample $s4,.Lcompare_even
    compare_sample $t4,.Ledge
    compare_sample $s4,.Lcompare_even
    subu    $t1,$s4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Lcompare_poll
     nop
    b       .Lreturn
     li     $v0,1
.Lcompare_even:
    b       .Ledge
     move   $s4,$t4
    .purgem compare_sample
    /* Preserve the edge handler and timed store PCs. */
    .org    .Lcompare_poll + 0x88, 0
#else
    mfc0    $t4,$9
    mfc0    $t1,$13
    andi    $t1,$t1,0x400
    bnez    $t1,.Ledge
     subu   $t1,$t4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Lcompare_poll
     move   $s4,$t4
    b       .Lreturn
     li     $v0,1
#endif
#endif
.Ledge:
#ifndef ZERO_FIRST_STORE_COMPARE_TIGHT
    mfc0    $t5,$9
#endif
#ifdef ZERO_FIRST_STORE_COMPARE
    move    $t6,$t5
    lw      $t7,16($s2)
#else
    sw      $s4,EDGE_LO($s1)
    sw      $t5,EDGE_HI($s1)
    sw      $s5,PREVIOUS($s1)
    sw      $v1,CURRENT($s1)
#endif
    addu    $t5,$t5,$s3
